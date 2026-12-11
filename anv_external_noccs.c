/*
 * VK_LAYER_cachyos_anv_external_noccs
 *
 * Workaround for a Mesa 26.3 regression in Intel ANV on Xe2/Xe3 GPUs
 * (Lunar Lake, Battlemage, Panther Lake):
 *
 * Mesa 26.3 enabled Flat-CCS buffer compression globally in anv_buffer.c
 * (unconditionally ORing compressed_mem_types into VkBuffer memoryTypeBits)
 * without excluding external/DMA-BUF buffers (unlike anv_image.c, which
 * checks external_handle_types). When an application allocates an exportable
 * DMA-BUF VkBuffer from memoryTypes[0] (DEVICE_LOCAL, compressed), ANV sets
 * ANV_BO_ALLOC_COMPRESSED and binds a compressed PAT index. External
 * consumers such as intel-media-driver (VA-API DRM_PRIME_2 linear NV12) then
 * read raw compressed bytes as uncompressed pixels, producing garbled video.
 *
 * This implicit layer:
 *   1. Probes Intel devices at vkCreateDevice to detect compressed memory
 *      type bits dynamically and activates ONLY if ANV still exposes them
 *      for external DMA-BUF VkBuffers (auto-disabling once upstream fixes it).
 *   2. Strips compressed memory type bits from memory requirements of
 *      external VkBuffers (leaving internal game/app buffers untouched).
 *   3. Remaps external vkAllocateMemory calls away from compressed memory
 *      types as a safety net.
 *
 * Opt-out: DISABLE_CACHYOS_ANV_EXTERNAL_NOCCS=1
 *
 * SPDX-License-Identifier: MIT
 */

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

#define LAYER_EXPORT __attribute__((visibility("default")))
#define INTEL_VENDOR_ID 0x8086u
#define HASH_EMPTY 0ULL
#define HASH_TOMBSTONE (~0ULL)

static inline void *dispatch_key(const void *obj) {
    return *(void *const *)obj;
}

static inline uint64_t buffer_to_u64(VkBuffer buf) {
#if defined(VK_USE_64_BIT_PTR_DEFINES) && (VK_USE_64_BIT_PTR_DEFINES == 1)
    return (uint64_t)(uintptr_t)buf;
#else
    return (uint64_t)buf;
#endif
}

static inline uint64_t hash_u64(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

/* ---- Lightweight external VkBuffer hash set ---- */

typedef struct {
    uint64_t *slots;
    size_t capacity; /* power of 2 */
    size_t used;     /* live + tombstones */
    size_t count;    /* live entries */
} BufferSet;

static bool bufset_rehash(BufferSet *set, size_t new_cap) {
    uint64_t *next = calloc(new_cap, sizeof(uint64_t));
    if (!next)
        return false;
    size_t mask = new_cap - 1;
    for (size_t i = 0; i < set->capacity; i++) {
        uint64_t k = set->slots[i];
        if (k == HASH_EMPTY || k == HASH_TOMBSTONE)
            continue;
        size_t idx = (size_t)hash_u64(k) & mask;
        while (next[idx] != HASH_EMPTY)
            idx = (idx + 1) & mask;
        next[idx] = k;
    }
    free(set->slots);
    set->slots = next;
    set->capacity = new_cap;
    set->used = set->count;
    return true;
}

static bool bufset_insert(BufferSet *set, uint64_t key) {
    if (key == HASH_EMPTY || key == HASH_TOMBSTONE)
        return false;
    if (set->capacity == 0) {
        if (!bufset_rehash(set, 32))
            return false;
    } else if ((set->used + 1) * 2 >= set->capacity) {
        size_t new_cap = (set->count * 4 >= set->capacity) ? set->capacity * 2 : set->capacity;
        if (!bufset_rehash(set, new_cap))
            return false;
    }
    size_t mask = set->capacity - 1;
    size_t idx = (size_t)hash_u64(key) & mask;
    size_t first_tombstone = SIZE_MAX;
    for (;;) {
        uint64_t cur = set->slots[idx];
        if (cur == key)
            return false;
        if (cur == HASH_EMPTY) {
            if (first_tombstone != SIZE_MAX) {
                set->slots[first_tombstone] = key;
            } else {
                set->slots[idx] = key;
                set->used++;
            }
            set->count++;
            return true;
        }
        if (cur == HASH_TOMBSTONE && first_tombstone == SIZE_MAX)
            first_tombstone = idx;
        idx = (idx + 1) & mask;
    }
}

static bool bufset_remove(BufferSet *set, uint64_t key) {
    if (set->capacity == 0 || key == HASH_EMPTY || key == HASH_TOMBSTONE)
        return false;
    size_t mask = set->capacity - 1;
    size_t idx = (size_t)hash_u64(key) & mask;
    for (;;) {
        uint64_t cur = set->slots[idx];
        if (cur == HASH_EMPTY)
            return false;
        if (cur == key) {
            set->slots[idx] = HASH_TOMBSTONE;
            set->count--;
            return true;
        }
        idx = (idx + 1) & mask;
    }
}

static bool bufset_contains(const BufferSet *set, uint64_t key) {
    if (set->capacity == 0 || key == HASH_EMPTY || key == HASH_TOMBSTONE)
        return false;
    size_t mask = set->capacity - 1;
    size_t idx = (size_t)hash_u64(key) & mask;
    for (;;) {
        uint64_t cur = set->slots[idx];
        if (cur == HASH_EMPTY)
            return false;
        if (cur == key)
            return true;
        idx = (idx + 1) & mask;
    }
}

/* ---- Instance and Device tables ---- */

typedef struct InstanceData {
    void *key;
    VkInstance instance;
    PFN_vkGetInstanceProcAddr next_gipa;
    PFN_vkDestroyInstance next_DestroyInstance;
    PFN_vkGetPhysicalDeviceProperties next_GetPhysicalDeviceProperties;
    PFN_vkGetPhysicalDeviceMemoryProperties next_GetPhysicalDeviceMemoryProperties;
    struct InstanceData *next;
} InstanceData;

typedef struct DeviceData {
    void *key;
    VkDevice device;
    bool active;
    uint32_t compressed_bits;
    uint32_t fallback_type[VK_MAX_MEMORY_TYPES];

    PFN_vkGetDeviceProcAddr next_gdpa;
    PFN_vkDestroyDevice next_DestroyDevice;
    PFN_vkCreateBuffer next_CreateBuffer;
    PFN_vkDestroyBuffer next_DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements next_GetBufferMemoryRequirements;
    PFN_vkGetBufferMemoryRequirements2 next_GetBufferMemoryRequirements2;
    PFN_vkGetBufferMemoryRequirements2 next_GetBufferMemoryRequirements2KHR;
    PFN_vkGetDeviceBufferMemoryRequirements next_GetDeviceBufferMemoryRequirements;
    PFN_vkGetDeviceBufferMemoryRequirements next_GetDeviceBufferMemoryRequirementsKHR;
    PFN_vkAllocateMemory next_AllocateMemory;

    _Atomic uint32_t external_buf_count;
    pthread_mutex_t buf_lock;
    BufferSet external_bufs;

    struct DeviceData *next;
} DeviceData;

static pthread_mutex_t g_tables_lock = PTHREAD_MUTEX_INITIALIZER;
static InstanceData *g_instances = NULL;
static DeviceData *g_devices = NULL;

static InstanceData *find_instance(const void *handle) {
    void *k = dispatch_key(handle);
    pthread_mutex_lock(&g_tables_lock);
    InstanceData *it = g_instances;
    while (it && it->key != k)
        it = it->next;
    pthread_mutex_unlock(&g_tables_lock);
    return it;
}

static DeviceData *find_device(VkDevice device) {
    void *k = dispatch_key(device);
    pthread_mutex_lock(&g_tables_lock);
    DeviceData *it = g_devices;
    while (it && it->key != k)
        it = it->next;
    pthread_mutex_unlock(&g_tables_lock);
    return it;
}

/* ---- pNext inspection helpers ---- */

static bool buffer_info_is_external(const VkBufferCreateInfo *info) {
    if (!info)
        return false;
    const VkBaseInStructure *ext = (const VkBaseInStructure *)info->pNext;
    while (ext) {
        if (ext->sType == VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO) {
            const VkExternalMemoryBufferCreateInfo *e =
                (const VkExternalMemoryBufferCreateInfo *)ext;
            if (e->handleTypes != 0)
                return true;
        }
        ext = ext->pNext;
    }
    return false;
}

static bool alloc_is_external(const VkMemoryAllocateInfo *info) {
    if (!info)
        return false;
    const VkBaseInStructure *ext = (const VkBaseInStructure *)info->pNext;
    while (ext) {
        if (ext->sType == VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO) {
            const VkExportMemoryAllocateInfo *e =
                (const VkExportMemoryAllocateInfo *)ext;
            if (e->handleTypes != 0)
                return true;
        } else if (ext->sType == VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR) {
            const VkImportMemoryFdInfoKHR *i =
                (const VkImportMemoryFdInfoKHR *)ext;
            if (i->handleType != 0)
                return true;
        }
        ext = ext->pNext;
    }
    return false;
}

/* ---- Dynamic Intel ANV probe ---- */

static uint32_t probe_image_mem_bits(
    VkDevice device,
    PFN_vkCreateImage fn_create,
    PFN_vkDestroyImage fn_destroy,
    PFN_vkGetImageMemoryRequirements fn_get_req,
    VkExternalMemoryHandleTypeFlags ext_types)
{
    VkExternalMemoryImageCreateInfo ext_info = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .pNext = NULL,
        .handleTypes = ext_types,
    };
    VkImageCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = ext_types ? &ext_info : NULL,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {1, 1, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage img = VK_NULL_HANDLE;
    if (fn_create(device, &ci, NULL, &img) != VK_SUCCESS)
        return 0;
    VkMemoryRequirements req;
    memset(&req, 0, sizeof(req));
    fn_get_req(device, img, &req);
    fn_destroy(device, img, NULL);
    return req.memoryTypeBits;
}

static uint32_t probe_buffer_mem_bits(
    VkDevice device,
    PFN_vkCreateBuffer fn_create,
    PFN_vkDestroyBuffer fn_destroy,
    PFN_vkGetBufferMemoryRequirements fn_get_req,
    VkExternalMemoryHandleTypeFlags ext_types)
{
    VkExternalMemoryBufferCreateInfo ext_info = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,
        .pNext = NULL,
        .handleTypes = ext_types,
    };
    VkBufferCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = ext_types ? &ext_info : NULL,
        .size = 256,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                 VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkBuffer buf = VK_NULL_HANDLE;
    if (fn_create(device, &ci, NULL, &buf) != VK_SUCCESS)
        return 0;
    VkMemoryRequirements req;
    memset(&req, 0, sizeof(req));
    fn_get_req(device, buf, &req);
    fn_destroy(device, buf, NULL);
    return req.memoryTypeBits;
}

static void probe_intel_device(
    DeviceData *dev,
    InstanceData *inst,
    VkPhysicalDevice physicalDevice)
{
    for (uint32_t i = 0; i < VK_MAX_MEMORY_TYPES; i++)
        dev->fallback_type[i] = VK_MAX_MEMORY_TYPES;

    if (!inst || !inst->next_GetPhysicalDeviceProperties ||
        !inst->next_GetPhysicalDeviceMemoryProperties)
        return;

    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof(props));
    inst->next_GetPhysicalDeviceProperties(physicalDevice, &props);
    if (props.vendorID != INTEL_VENDOR_ID)
        return;

    PFN_vkCreateImage fn_create_img =
        (PFN_vkCreateImage)dev->next_gdpa(dev->device, "vkCreateImage");
    PFN_vkDestroyImage fn_destroy_img =
        (PFN_vkDestroyImage)dev->next_gdpa(dev->device, "vkDestroyImage");
    PFN_vkGetImageMemoryRequirements fn_get_img_req =
        (PFN_vkGetImageMemoryRequirements)dev->next_gdpa(
            dev->device, "vkGetImageMemoryRequirements");

    if (!fn_create_img || !fn_destroy_img || !fn_get_img_req ||
        !dev->next_CreateBuffer || !dev->next_DestroyBuffer ||
        !dev->next_GetBufferMemoryRequirements)
        return;

    uint32_t img_int_bits = probe_image_mem_bits(
        dev->device, fn_create_img, fn_destroy_img, fn_get_img_req, 0);
    VkExternalMemoryHandleTypeFlags ext_handle =
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    uint32_t img_ext_bits = probe_image_mem_bits(
        dev->device, fn_create_img, fn_destroy_img, fn_get_img_req, ext_handle);
    if (img_ext_bits == 0) {
        ext_handle = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
        img_ext_bits = probe_image_mem_bits(
            dev->device, fn_create_img, fn_destroy_img, fn_get_img_req, ext_handle);
    }

    uint32_t compressed_bits = img_int_bits & ~img_ext_bits;
    if (compressed_bits == 0)
        return;

    uint32_t buf_ext_bits = probe_buffer_mem_bits(
        dev->device, dev->next_CreateBuffer, dev->next_DestroyBuffer,
        dev->next_GetBufferMemoryRequirements, ext_handle);
    if ((buf_ext_bits & compressed_bits) == 0) {
        /* Upstream Mesa already excludes compressed types for external buffers. */
        return;
    }

    VkPhysicalDeviceMemoryProperties mem_props;
    memset(&mem_props, 0, sizeof(mem_props));
    inst->next_GetPhysicalDeviceMemoryProperties(physicalDevice, &mem_props);

    uint32_t safe_bits = img_ext_bits & ~compressed_bits;
    if (safe_bits == 0)
        return;

    for (uint32_t i = 0; i < mem_props.memoryTypeCount && i < VK_MAX_MEMORY_TYPES; i++) {
        if (!(compressed_bits & (1u << i)))
            continue;
        uint32_t want_heap = mem_props.memoryTypes[i].heapIndex;
        VkMemoryPropertyFlags want_flags = mem_props.memoryTypes[i].propertyFlags;

        uint32_t best = VK_MAX_MEMORY_TYPES;
        int best_score = 1000000;
        for (uint32_t j = 0; j < mem_props.memoryTypeCount && j < VK_MAX_MEMORY_TYPES; j++) {
            if (!(safe_bits & (1u << j)))
                continue;
            VkMemoryPropertyFlags jf = mem_props.memoryTypes[j].propertyFlags;
            int penalty = 0;
            if (mem_props.memoryTypes[j].heapIndex != want_heap)
                penalty += 1000;
            if ((jf & want_flags) != want_flags)
                penalty += 100;
            penalty += __builtin_popcount(jf);
            if (penalty < best_score) {
                best_score = penalty;
                best = j;
            }
        }
        dev->fallback_type[i] = best;
    }

    dev->compressed_bits = compressed_bits;
    dev->active = true;
}

/* ---- Intercepted device functions ---- */

static VkResult VKAPI_CALL layer_CreateBuffer(
    VkDevice device,
    const VkBufferCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkBuffer *pBuffer)
{
    DeviceData *dev = find_device(device);
    VkResult res = dev->next_CreateBuffer(device, pCreateInfo, pAllocator, pBuffer);
    if (res == VK_SUCCESS && dev->active && pBuffer && *pBuffer != VK_NULL_HANDLE &&
        buffer_info_is_external(pCreateInfo)) {
        pthread_mutex_lock(&dev->buf_lock);
        if (bufset_insert(&dev->external_bufs, buffer_to_u64(*pBuffer)))
            atomic_fetch_add_explicit(&dev->external_buf_count, 1, memory_order_release);
        pthread_mutex_unlock(&dev->buf_lock);
    }
    return res;
}

static void VKAPI_CALL layer_DestroyBuffer(
    VkDevice device,
    VkBuffer buffer,
    const VkAllocationCallbacks *pAllocator)
{
    DeviceData *dev = find_device(device);
    if (dev->active && buffer != VK_NULL_HANDLE &&
        atomic_load_explicit(&dev->external_buf_count, memory_order_acquire) != 0) {
        pthread_mutex_lock(&dev->buf_lock);
        if (bufset_remove(&dev->external_bufs, buffer_to_u64(buffer)))
            atomic_fetch_sub_explicit(&dev->external_buf_count, 1, memory_order_release);
        pthread_mutex_unlock(&dev->buf_lock);
    }
    dev->next_DestroyBuffer(device, buffer, pAllocator);
}

static bool is_tracked_external_buffer(DeviceData *dev, VkBuffer buffer) {
    if (!dev->active || buffer == VK_NULL_HANDLE)
        return false;
    if (atomic_load_explicit(&dev->external_buf_count, memory_order_acquire) == 0)
        return false;
    pthread_mutex_lock(&dev->buf_lock);
    bool found = bufset_contains(&dev->external_bufs, buffer_to_u64(buffer));
    pthread_mutex_unlock(&dev->buf_lock);
    return found;
}

static inline void strip_compressed_bits(DeviceData *dev, VkMemoryRequirements *req) {
    uint32_t filtered = req->memoryTypeBits & ~dev->compressed_bits;
    if (filtered != 0)
        req->memoryTypeBits = filtered;
}

static void VKAPI_CALL layer_GetBufferMemoryRequirements(
    VkDevice device,
    VkBuffer buffer,
    VkMemoryRequirements *pMemoryRequirements)
{
    DeviceData *dev = find_device(device);
    dev->next_GetBufferMemoryRequirements(device, buffer, pMemoryRequirements);
    if (pMemoryRequirements && is_tracked_external_buffer(dev, buffer))
        strip_compressed_bits(dev, pMemoryRequirements);
}

static void VKAPI_CALL layer_GetBufferMemoryRequirements2(
    VkDevice device,
    const VkBufferMemoryRequirementsInfo2 *pInfo,
    VkMemoryRequirements2 *pMemoryRequirements)
{
    DeviceData *dev = find_device(device);
    dev->next_GetBufferMemoryRequirements2(device, pInfo, pMemoryRequirements);
    if (pInfo && pMemoryRequirements && is_tracked_external_buffer(dev, pInfo->buffer))
        strip_compressed_bits(dev, &pMemoryRequirements->memoryRequirements);
}

static void VKAPI_CALL layer_GetBufferMemoryRequirements2KHR(
    VkDevice device,
    const VkBufferMemoryRequirementsInfo2 *pInfo,
    VkMemoryRequirements2 *pMemoryRequirements)
{
    DeviceData *dev = find_device(device);
    dev->next_GetBufferMemoryRequirements2KHR(device, pInfo, pMemoryRequirements);
    if (pInfo && pMemoryRequirements && is_tracked_external_buffer(dev, pInfo->buffer))
        strip_compressed_bits(dev, &pMemoryRequirements->memoryRequirements);
}

static void VKAPI_CALL layer_GetDeviceBufferMemoryRequirements(
    VkDevice device,
    const VkDeviceBufferMemoryRequirements *pInfo,
    VkMemoryRequirements2 *pMemoryRequirements)
{
    DeviceData *dev = find_device(device);
    dev->next_GetDeviceBufferMemoryRequirements(device, pInfo, pMemoryRequirements);
    if (dev->active && pInfo && pMemoryRequirements &&
        buffer_info_is_external(pInfo->pCreateInfo))
        strip_compressed_bits(dev, &pMemoryRequirements->memoryRequirements);
}

static void VKAPI_CALL layer_GetDeviceBufferMemoryRequirementsKHR(
    VkDevice device,
    const VkDeviceBufferMemoryRequirements *pInfo,
    VkMemoryRequirements2 *pMemoryRequirements)
{
    DeviceData *dev = find_device(device);
    dev->next_GetDeviceBufferMemoryRequirementsKHR(device, pInfo, pMemoryRequirements);
    if (dev->active && pInfo && pMemoryRequirements &&
        buffer_info_is_external(pInfo->pCreateInfo))
        strip_compressed_bits(dev, &pMemoryRequirements->memoryRequirements);
}

static VkResult VKAPI_CALL layer_AllocateMemory(
    VkDevice device,
    const VkMemoryAllocateInfo *pAllocateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDeviceMemory *pMemory)
{
    DeviceData *dev = find_device(device);
    if (dev->active && pAllocateInfo &&
        pAllocateInfo->memoryTypeIndex < VK_MAX_MEMORY_TYPES &&
        (dev->compressed_bits & (1u << pAllocateInfo->memoryTypeIndex)) &&
        alloc_is_external(pAllocateInfo)) {
        uint32_t fb = dev->fallback_type[pAllocateInfo->memoryTypeIndex];
        if (fb < VK_MAX_MEMORY_TYPES) {
            VkMemoryAllocateInfo patched = *pAllocateInfo;
            patched.memoryTypeIndex = fb;
            return dev->next_AllocateMemory(device, &patched, pAllocator, pMemory);
        }
    }
    return dev->next_AllocateMemory(device, pAllocateInfo, pAllocator, pMemory);
}

/* ---- Instance / Device lifecycle ---- */

static VkResult VKAPI_CALL layer_CreateInstance(
    const VkInstanceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkInstance *pInstance)
{
    VkLayerInstanceCreateInfo *chain = (VkLayerInstanceCreateInfo *)pCreateInfo->pNext;
    while (chain && !(chain->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO &&
                      chain->function == VK_LAYER_LINK_INFO)) {
        chain = (VkLayerInstanceCreateInfo *)chain->pNext;
    }
    if (!chain || !chain->u.pLayerInfo)
        return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr next_gipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    chain->u.pLayerInfo = chain->u.pLayerInfo->pNext;

    PFN_vkCreateInstance next_create =
        (PFN_vkCreateInstance)next_gipa(VK_NULL_HANDLE, "vkCreateInstance");
    if (!next_create)
        return VK_ERROR_INITIALIZATION_FAILED;

    VkResult res = next_create(pCreateInfo, pAllocator, pInstance);
    if (res != VK_SUCCESS)
        return res;

    InstanceData *inst = calloc(1, sizeof(*inst));
    if (!inst)
        return VK_ERROR_OUT_OF_HOST_MEMORY;

    inst->key = dispatch_key(*pInstance);
    inst->instance = *pInstance;
    inst->next_gipa = next_gipa;
    inst->next_DestroyInstance =
        (PFN_vkDestroyInstance)next_gipa(*pInstance, "vkDestroyInstance");
    inst->next_GetPhysicalDeviceProperties =
        (PFN_vkGetPhysicalDeviceProperties)next_gipa(
            *pInstance, "vkGetPhysicalDeviceProperties");
    inst->next_GetPhysicalDeviceMemoryProperties =
        (PFN_vkGetPhysicalDeviceMemoryProperties)next_gipa(
            *pInstance, "vkGetPhysicalDeviceMemoryProperties");

    pthread_mutex_lock(&g_tables_lock);
    inst->next = g_instances;
    g_instances = inst;
    pthread_mutex_unlock(&g_tables_lock);

    return VK_SUCCESS;
}

static void VKAPI_CALL layer_DestroyInstance(
    VkInstance instance,
    const VkAllocationCallbacks *pAllocator)
{
    if (instance == VK_NULL_HANDLE)
        return;
    void *k = dispatch_key(instance);
    InstanceData *found = NULL;

    pthread_mutex_lock(&g_tables_lock);
    InstanceData **pp = &g_instances;
    while (*pp) {
        if ((*pp)->key == k) {
            found = *pp;
            *pp = found->next;
            break;
        }
        pp = &(*pp)->next;
    }
    pthread_mutex_unlock(&g_tables_lock);

    if (found) {
        if (found->next_DestroyInstance)
            found->next_DestroyInstance(instance, pAllocator);
        free(found);
    }
}

static VkResult VKAPI_CALL layer_CreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDevice *pDevice)
{
    VkLayerDeviceCreateInfo *chain = (VkLayerDeviceCreateInfo *)pCreateInfo->pNext;
    while (chain && !(chain->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO &&
                      chain->function == VK_LAYER_LINK_INFO)) {
        chain = (VkLayerDeviceCreateInfo *)chain->pNext;
    }
    if (!chain || !chain->u.pLayerInfo)
        return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr next_gipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr next_gdpa = chain->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    chain->u.pLayerInfo = chain->u.pLayerInfo->pNext;

    InstanceData *inst = find_instance(physicalDevice);
    VkInstance vk_inst = inst ? inst->instance : VK_NULL_HANDLE;
    PFN_vkCreateDevice next_create =
        (PFN_vkCreateDevice)next_gipa(vk_inst, "vkCreateDevice");
    if (!next_create)
        return VK_ERROR_INITIALIZATION_FAILED;

    VkResult res = next_create(physicalDevice, pCreateInfo, pAllocator, pDevice);
    if (res != VK_SUCCESS)
        return res;

    DeviceData *dev = calloc(1, sizeof(*dev));
    if (!dev)
        return VK_ERROR_OUT_OF_HOST_MEMORY;

    dev->key = dispatch_key(*pDevice);
    dev->device = *pDevice;
    dev->next_gdpa = next_gdpa;
    dev->next_DestroyDevice =
        (PFN_vkDestroyDevice)next_gdpa(*pDevice, "vkDestroyDevice");
    dev->next_CreateBuffer =
        (PFN_vkCreateBuffer)next_gdpa(*pDevice, "vkCreateBuffer");
    dev->next_DestroyBuffer =
        (PFN_vkDestroyBuffer)next_gdpa(*pDevice, "vkDestroyBuffer");
    dev->next_GetBufferMemoryRequirements =
        (PFN_vkGetBufferMemoryRequirements)next_gdpa(
            *pDevice, "vkGetBufferMemoryRequirements");
    dev->next_GetBufferMemoryRequirements2 =
        (PFN_vkGetBufferMemoryRequirements2)next_gdpa(
            *pDevice, "vkGetBufferMemoryRequirements2");
    dev->next_GetBufferMemoryRequirements2KHR =
        (PFN_vkGetBufferMemoryRequirements2)next_gdpa(
            *pDevice, "vkGetBufferMemoryRequirements2KHR");
    dev->next_GetDeviceBufferMemoryRequirements =
        (PFN_vkGetDeviceBufferMemoryRequirements)next_gdpa(
            *pDevice, "vkGetDeviceBufferMemoryRequirements");
    dev->next_GetDeviceBufferMemoryRequirementsKHR =
        (PFN_vkGetDeviceBufferMemoryRequirements)next_gdpa(
            *pDevice, "vkGetDeviceBufferMemoryRequirementsKHR");
    dev->next_AllocateMemory =
        (PFN_vkAllocateMemory)next_gdpa(*pDevice, "vkAllocateMemory");

    atomic_init(&dev->external_buf_count, 0);
    pthread_mutex_init(&dev->buf_lock, NULL);

    probe_intel_device(dev, inst, physicalDevice);

    pthread_mutex_lock(&g_tables_lock);
    dev->next = g_devices;
    g_devices = dev;
    pthread_mutex_unlock(&g_tables_lock);

    return VK_SUCCESS;
}

static void VKAPI_CALL layer_DestroyDevice(
    VkDevice device,
    const VkAllocationCallbacks *pAllocator)
{
    if (device == VK_NULL_HANDLE)
        return;
    void *k = dispatch_key(device);
    DeviceData *found = NULL;

    pthread_mutex_lock(&g_tables_lock);
    DeviceData **pp = &g_devices;
    while (*pp) {
        if ((*pp)->key == k) {
            found = *pp;
            *pp = found->next;
            break;
        }
        pp = &(*pp)->next;
    }
    pthread_mutex_unlock(&g_tables_lock);

    if (found) {
        if (found->next_DestroyDevice)
            found->next_DestroyDevice(device, pAllocator);
        free(found->external_bufs.slots);
        pthread_mutex_destroy(&found->buf_lock);
        free(found);
    }
}

/* ---- Loader entry points ---- */

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
layer_GetDeviceProcAddr(VkDevice device, const char *pName)
{
    if (!pName)
        return NULL;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0)
        return (PFN_vkVoidFunction)layer_GetDeviceProcAddr;
    if (strcmp(pName, "vkDestroyDevice") == 0)
        return (PFN_vkVoidFunction)layer_DestroyDevice;

    DeviceData *dev = device ? find_device(device) : NULL;
    if (!dev)
        return NULL;

    if (dev->active) {
        if (strcmp(pName, "vkCreateBuffer") == 0 && dev->next_CreateBuffer)
            return (PFN_vkVoidFunction)layer_CreateBuffer;
        if (strcmp(pName, "vkDestroyBuffer") == 0 && dev->next_DestroyBuffer)
            return (PFN_vkVoidFunction)layer_DestroyBuffer;
        if (strcmp(pName, "vkGetBufferMemoryRequirements") == 0 &&
            dev->next_GetBufferMemoryRequirements)
            return (PFN_vkVoidFunction)layer_GetBufferMemoryRequirements;
        if (strcmp(pName, "vkGetBufferMemoryRequirements2") == 0 &&
            dev->next_GetBufferMemoryRequirements2)
            return (PFN_vkVoidFunction)layer_GetBufferMemoryRequirements2;
        if (strcmp(pName, "vkGetBufferMemoryRequirements2KHR") == 0 &&
            dev->next_GetBufferMemoryRequirements2KHR)
            return (PFN_vkVoidFunction)layer_GetBufferMemoryRequirements2KHR;
        if (strcmp(pName, "vkGetDeviceBufferMemoryRequirements") == 0 &&
            dev->next_GetDeviceBufferMemoryRequirements)
            return (PFN_vkVoidFunction)layer_GetDeviceBufferMemoryRequirements;
        if (strcmp(pName, "vkGetDeviceBufferMemoryRequirementsKHR") == 0 &&
            dev->next_GetDeviceBufferMemoryRequirementsKHR)
            return (PFN_vkVoidFunction)layer_GetDeviceBufferMemoryRequirementsKHR;
        if (strcmp(pName, "vkAllocateMemory") == 0 && dev->next_AllocateMemory)
            return (PFN_vkVoidFunction)layer_AllocateMemory;
    }

    return dev->next_gdpa(device, pName);
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
layer_GetInstanceProcAddr(VkInstance instance, const char *pName)
{
    if (!pName)
        return NULL;
    if (strcmp(pName, "vkGetInstanceProcAddr") == 0)
        return (PFN_vkVoidFunction)layer_GetInstanceProcAddr;
    if (strcmp(pName, "vkCreateInstance") == 0)
        return (PFN_vkVoidFunction)layer_CreateInstance;
    if (strcmp(pName, "vkDestroyInstance") == 0)
        return (PFN_vkVoidFunction)layer_DestroyInstance;
    if (strcmp(pName, "vkCreateDevice") == 0)
        return (PFN_vkVoidFunction)layer_CreateDevice;
    if (!instance)
        return NULL;

    /* Device functions dispatched through vkGetInstanceProcAddr */
    if (strcmp(pName, "vkDestroyDevice") == 0)
        return (PFN_vkVoidFunction)layer_DestroyDevice;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0)
        return (PFN_vkVoidFunction)layer_GetDeviceProcAddr;
    if (strcmp(pName, "vkCreateBuffer") == 0)
        return (PFN_vkVoidFunction)layer_CreateBuffer;
    if (strcmp(pName, "vkDestroyBuffer") == 0)
        return (PFN_vkVoidFunction)layer_DestroyBuffer;
    if (strcmp(pName, "vkGetBufferMemoryRequirements") == 0)
        return (PFN_vkVoidFunction)layer_GetBufferMemoryRequirements;
    if (strcmp(pName, "vkGetBufferMemoryRequirements2") == 0)
        return (PFN_vkVoidFunction)layer_GetBufferMemoryRequirements2;
    if (strcmp(pName, "vkGetBufferMemoryRequirements2KHR") == 0)
        return (PFN_vkVoidFunction)layer_GetBufferMemoryRequirements2KHR;
    if (strcmp(pName, "vkGetDeviceBufferMemoryRequirements") == 0)
        return (PFN_vkVoidFunction)layer_GetDeviceBufferMemoryRequirements;
    if (strcmp(pName, "vkGetDeviceBufferMemoryRequirementsKHR") == 0)
        return (PFN_vkVoidFunction)layer_GetDeviceBufferMemoryRequirementsKHR;
    if (strcmp(pName, "vkAllocateMemory") == 0)
        return (PFN_vkVoidFunction)layer_AllocateMemory;

    InstanceData *inst = find_instance(instance);
    if (!inst)
        return NULL;
    return inst->next_gipa(instance, pName);
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *pVersionStruct)
{
    if (!pVersionStruct || pVersionStruct->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (pVersionStruct->loaderLayerInterfaceVersion > 2)
        pVersionStruct->loaderLayerInterfaceVersion = 2;
    pVersionStruct->pfnGetInstanceProcAddr = layer_GetInstanceProcAddr;
    pVersionStruct->pfnGetDeviceProcAddr = layer_GetDeviceProcAddr;
    pVersionStruct->pfnGetPhysicalDeviceProcAddr = NULL;
    return VK_SUCCESS;
}
