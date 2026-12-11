/*
 * Behavioral test for VK_LAYER_cachyos_anv_external_noccs on Intel Xe2/Xe3 ANV.
 *
 * Expects --expect-fixed (layer active) or --expect-bug (layer disabled).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#define CHECK(expr)                                                          \
    do {                                                                     \
        VkResult _r = (expr);                                                \
        if (_r != VK_SUCCESS) {                                              \
            fprintf(stderr, "FAIL: %s returned %d\n", #expr, (int)_r);       \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(int argc, char **argv) {
    int expect_fixed = 1;
    if (argc > 1 && strcmp(argv[1], "--expect-bug") == 0)
        expect_fixed = 0;

    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "test_anv_external_noccs",
        .apiVersion = VK_API_VERSION_1_3,
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    VkInstance inst = VK_NULL_HANDLE;
    CHECK(vkCreateInstance(&ici, NULL, &inst));

    uint32_t dev_count = 0;
    CHECK(vkEnumeratePhysicalDevices(inst, &dev_count, NULL));
    VkPhysicalDevice *devs = calloc(dev_count, sizeof(*devs));
    CHECK(vkEnumeratePhysicalDevices(inst, &dev_count, devs));

    VkPhysicalDevice intel = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props;
    for (uint32_t i = 0; i < dev_count; i++) {
        vkGetPhysicalDeviceProperties(devs[i], &props);
        if (props.vendorID == 0x8086) {
            intel = devs[i];
            break;
        }
    }
    free(devs);
    if (!intel) {
        fprintf(stderr, "SKIP: no Intel Vulkan device found\n");
        vkDestroyInstance(inst, NULL);
        return 0;
    }
    printf("Testing on: %s (vendor=0x%04x, driverVersion=0x%x)\n",
           props.deviceName, props.vendorID, props.driverVersion);

    const char *exts[] = {
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
    };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = 0,
        .queueCount = 1,
        .pQueuePriorities = &prio,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    CHECK(vkCreateDevice(intel, &dci, NULL, &dev));

    /* Probe compressed bits via internal vs external VkImage */
    VkImageCreateInfo img_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {64, 64, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage img_int = VK_NULL_HANDLE, img_ext = VK_NULL_HANDLE;
    CHECK(vkCreateImage(dev, &img_ci, NULL, &img_int));
    VkExternalMemoryImageCreateInfo img_ext_info = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
    };
    img_ci.pNext = &img_ext_info;
    CHECK(vkCreateImage(dev, &img_ci, NULL, &img_ext));

    VkMemoryRequirements req_img_int, req_img_ext;
    vkGetImageMemoryRequirements(dev, img_int, &req_img_int);
    vkGetImageMemoryRequirements(dev, img_ext, &req_img_ext);
    vkDestroyImage(dev, img_int, NULL);
    vkDestroyImage(dev, img_ext, NULL);

    uint32_t compressed_bits = req_img_int.memoryTypeBits & ~req_img_ext.memoryTypeBits;
    printf("Image bits: internal=0x%x external=0x%x compressed=0x%x\n",
           req_img_int.memoryTypeBits, req_img_ext.memoryTypeBits, compressed_bits);
    if (compressed_bits == 0) {
        fprintf(stderr, "FAIL: expected compressed memory type bit on Xe2/Xe3\n");
        vkDestroyDevice(dev, NULL);
        vkDestroyInstance(inst, NULL);
        return 1;
    }

    /* 1. Internal VkBuffer must STILL expose compressed_bits (game perf intact!) */
    VkBufferCreateInfo buf_int_ci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = 4096,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkBuffer buf_int = VK_NULL_HANDLE;
    CHECK(vkCreateBuffer(dev, &buf_int_ci, NULL, &buf_int));
    VkMemoryRequirements req_buf_int;
    vkGetBufferMemoryRequirements(dev, buf_int, &req_buf_int);
    vkDestroyBuffer(dev, buf_int, NULL);
    printf("Internal VkBuffer memoryTypeBits: 0x%x\n", req_buf_int.memoryTypeBits);
    if ((req_buf_int.memoryTypeBits & compressed_bits) != compressed_bits) {
        fprintf(stderr, "FAIL: internal VkBuffer lost compressed memoryTypeBits!\n");
        return 1;
    }

    /* 2. External DMA-BUF VkBuffer via all 3 query paths */
    VkExternalMemoryBufferCreateInfo buf_ext_info = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
    };
    VkBufferCreateInfo buf_ext_ci = buf_int_ci;
    buf_ext_ci.pNext = &buf_ext_info;

    VkBuffer buf_ext = VK_NULL_HANDLE;
    CHECK(vkCreateBuffer(dev, &buf_ext_ci, NULL, &buf_ext));

    VkMemoryRequirements req1;
    vkGetBufferMemoryRequirements(dev, buf_ext, &req1);

    VkBufferMemoryRequirementsInfo2 info2 = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2,
        .buffer = buf_ext,
    };
    VkMemoryRequirements2 req2 = {.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    vkGetBufferMemoryRequirements2(dev, &info2, &req2);

    VkDeviceBufferMemoryRequirements dinfo = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS,
        .pCreateInfo = &buf_ext_ci,
    };
    VkMemoryRequirements2 req3 = {.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    vkGetDeviceBufferMemoryRequirements(dev, &dinfo, &req3);

    printf("External VkBuffer memoryTypeBits: req1=0x%x req2=0x%x req3=0x%x\n",
           req1.memoryTypeBits,
           req2.memoryRequirements.memoryTypeBits,
           req3.memoryRequirements.memoryTypeBits);

    if (expect_fixed) {
        if ((req1.memoryTypeBits & compressed_bits) != 0 ||
            (req2.memoryRequirements.memoryTypeBits & compressed_bits) != 0 ||
            (req3.memoryRequirements.memoryTypeBits & compressed_bits) != 0) {
            fprintf(stderr, "FAIL: compressed bit was NOT stripped for external VkBuffer!\n");
            return 1;
        }
    } else {
        if ((req1.memoryTypeBits & compressed_bits) == 0) {
            fprintf(stderr, "FAIL: expected baseline bug (compressed bit present) when layer disabled!\n");
            return 1;
        }
    }

    /* 3. Allocate with VkExportMemoryAllocateInfo deliberately passing compressed type 0 */
    if (expect_fixed) {
        uint32_t comp_idx = (uint32_t)__builtin_ctz(compressed_bits);
        VkExportMemoryAllocateInfo exp_ai = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
        };
        VkMemoryAllocateInfo ai = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = &exp_ai,
            .allocationSize = req1.size,
            .memoryTypeIndex = comp_idx,
        };
        VkDeviceMemory mem = VK_NULL_HANDLE;
        CHECK(vkAllocateMemory(dev, &ai, NULL, &mem));
        CHECK(vkBindBufferMemory(dev, buf_ext, mem, 0));

        PFN_vkGetMemoryFdKHR fn_get_fd =
            (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(dev, "vkGetMemoryFdKHR");
        if (!fn_get_fd) {
            fprintf(stderr, "FAIL: vkGetMemoryFdKHR not found\n");
            return 1;
        }
        VkMemoryGetFdInfoKHR fd_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
            .memory = mem,
            .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
        };
        int fd = -1;
        CHECK(fn_get_fd(dev, &fd_info, &fd));
        if (fd < 0) {
            fprintf(stderr, "FAIL: invalid DMA-BUF fd\n");
            return 1;
        }
        close(fd);
        vkFreeMemory(dev, mem, NULL);
        printf("Exported DMA-BUF fd successfully via remapped vkAllocateMemory!\n");
    }

    vkDestroyBuffer(dev, buf_ext, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    printf("PASS (%s)\n", expect_fixed ? "layer active" : "baseline bug reproduced");
    return 0;
}
