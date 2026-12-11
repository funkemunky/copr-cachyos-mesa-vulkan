# Repackages CachyOS's prebuilt Mesa (cachyos-v3 repo) for Fedora.
# scripts/update.py rewrites the five %%global version fields below and SHA256SUMS.
%global cachyos_epoch 3
%global cachyos_version 26.3.2
%global cachyos_release 1
%global lib32_release 1
%global spec_release 3

%global cachyos_repo https://mirror.cachyos.org/repo/x86_64_v3/cachyos-v3
%global evr64 %{cachyos_epoch}:%{cachyos_version}-%{cachyos_release}
%global evr32 %{cachyos_epoch}:%{cachyos_version}-%{lib32_release}
%global pkgsfx x86_64_v3.pkg.tar.zst
%global drivers asahi broadcom dzn freedreno intel nouveau panfrost powervr radeon swrast virtio

%ifarch x86_64
%global icd_arch x86_64
%global lib_arch 64
%global cachy_libdir usr/lib
%else
%global icd_arch i686
%global lib_arch 32
%global cachy_libdir usr/lib32
%endif

# Prebuilt, already stripped binaries.
%global debug_package %{nil}
%global __strip /bin/true
%global _build_id_links none

Name:           mesa-cachyos
Version:        %{cachyos_version}
Release:        %{cachyos_release}.%{lib32_release}.%{spec_release}%{?dist}
Summary:        Mesa graphics drivers from CachyOS (x86-64-v3 binaries)
License:        MIT AND BSD-3-Clause AND SGI-B-2.0
URL:            https://cachyos.org/
ExclusiveArch:  x86_64 %{ix86}

Source0:        SHA256SUMS
Source1:        %{cachyos_repo}/mesa-%{evr64}-%{pkgsfx}
Source2:        %{cachyos_repo}/vulkan-mesa-implicit-layers-%{evr64}-%{pkgsfx}
Source3:        %{cachyos_repo}/opencl-mesa-%{evr64}-%{pkgsfx}
Source10:       %{cachyos_repo}/vulkan-asahi-%{evr64}-%{pkgsfx}
Source11:       %{cachyos_repo}/vulkan-broadcom-%{evr64}-%{pkgsfx}
Source12:       %{cachyos_repo}/vulkan-dzn-%{evr64}-%{pkgsfx}
Source13:       %{cachyos_repo}/vulkan-freedreno-%{evr64}-%{pkgsfx}
Source14:       %{cachyos_repo}/vulkan-intel-%{evr64}-%{pkgsfx}
Source15:       %{cachyos_repo}/vulkan-nouveau-%{evr64}-%{pkgsfx}
Source16:       %{cachyos_repo}/vulkan-panfrost-%{evr64}-%{pkgsfx}
Source17:       %{cachyos_repo}/vulkan-powervr-%{evr64}-%{pkgsfx}
Source18:       %{cachyos_repo}/vulkan-radeon-%{evr64}-%{pkgsfx}
Source19:       %{cachyos_repo}/vulkan-swrast-%{evr64}-%{pkgsfx}
Source20:       %{cachyos_repo}/vulkan-virtio-%{evr64}-%{pkgsfx}
Source30:       %{cachyos_repo}/lib32-vulkan-mesa-implicit-layers-%{evr32}-%{pkgsfx}
Source31:       %{cachyos_repo}/lib32-vulkan-asahi-%{evr32}-%{pkgsfx}
Source32:       %{cachyos_repo}/lib32-vulkan-broadcom-%{evr32}-%{pkgsfx}
Source33:       %{cachyos_repo}/lib32-vulkan-dzn-%{evr32}-%{pkgsfx}
Source34:       %{cachyos_repo}/lib32-vulkan-freedreno-%{evr32}-%{pkgsfx}
Source35:       %{cachyos_repo}/lib32-vulkan-intel-%{evr32}-%{pkgsfx}
Source36:       %{cachyos_repo}/lib32-vulkan-nouveau-%{evr32}-%{pkgsfx}
Source37:       %{cachyos_repo}/lib32-vulkan-panfrost-%{evr32}-%{pkgsfx}
Source38:       %{cachyos_repo}/lib32-vulkan-powervr-%{evr32}-%{pkgsfx}
Source39:       %{cachyos_repo}/lib32-vulkan-radeon-%{evr32}-%{pkgsfx}
Source40:       %{cachyos_repo}/lib32-vulkan-swrast-%{evr32}-%{pkgsfx}
Source41:       %{cachyos_repo}/lib32-vulkan-virtio-%{evr32}-%{pkgsfx}
Source42:       %{cachyos_repo}/lib32-mesa-%{evr32}-%{pkgsfx}
Source43:       %{cachyos_repo}/lib32-opencl-mesa-%{evr32}-%{pkgsfx}
Source50:       anv_external_noccs.c
Source51:       VkLayer_cachyos_anv_external_noccs.json

BuildRequires:  tar
BuildRequires:  zstd
BuildRequires:  coreutils
BuildRequires:  sed
BuildRequires:  grep
BuildRequires:  gcc
BuildRequires:  vulkan-headers

Requires:       mesa-dri-drivers-cachyos%{?_isa} = %{version}-%{release}
Requires:       mesa-libGL-cachyos%{?_isa} = %{version}-%{release}
Requires:       mesa-libEGL-cachyos%{?_isa} = %{version}-%{release}
Requires:       mesa-libgbm-cachyos%{?_isa} = %{version}-%{release}
Requires:       mesa-vulkan-drivers-cachyos%{?_isa} = %{version}-%{release}
%ifarch x86_64
Recommends:     mesa-libOpenCL-cachyos%{?_isa} = %{version}-%{release}
%endif

%description
Metapackage that installs CachyOS's prebuilt Mesa (x86-64-v3) OpenGL, EGL,
GBM, VA-API and Vulkan drivers in place of Fedora's Mesa packages.

%package -n mesa-dri-drivers-cachyos
Summary:        Mesa Gallium DRI, GBM backend and VA-API drivers from CachyOS
Requires:       mesa-filesystem%{?_isa}
Requires:       mesa-libgbm-cachyos%{?_isa} = %{version}-%{release}
Provides:       mesa-dri-drivers = %{version}-%{release}
Provides:       mesa-dri-drivers%{?_isa} = %{version}-%{release}
Provides:       mesa-va-drivers = %{version}-%{release}
Provides:       mesa-va-drivers%{?_isa} = %{version}-%{release}
Conflicts:      mesa-dri-drivers%{?_isa}
Conflicts:      mesa-va-drivers%{?_isa}
Conflicts:      mesa-va-drivers-freeworld%{?_isa}

%description -n mesa-dri-drivers-cachyos
Prebuilt Mesa Gallium megadriver, DRI loader stubs, GBM backend, and VA-API
video acceleration drivers (including all CachyOS-enabled codecs) from
CachyOS's cachyos-v3 repository. Patches libgallium's DT_NEEDED entry from
libsensors.so.5 to Fedora's libsensors.so.4.

%package -n mesa-libGL-cachyos
Summary:        Mesa GLX vendor library from CachyOS
Requires:       mesa-dri-drivers-cachyos%{?_isa} = %{version}-%{release}
Requires:       libglvnd-glx%{?_isa}
Provides:       mesa-libGL = %{version}-%{release}
Provides:       mesa-libGL%{?_isa} = %{version}-%{release}
Conflicts:      mesa-libGL%{?_isa}

%description -n mesa-libGL-cachyos
Prebuilt Mesa GLX vendor library (libGLX_mesa and libGLX_system) from
CachyOS's cachyos-v3 repository, repackaged for Fedora.

%package -n mesa-libEGL-cachyos
Summary:        Mesa EGL vendor library from CachyOS
Requires:       mesa-dri-drivers-cachyos%{?_isa} = %{version}-%{release}
Requires:       mesa-libgbm-cachyos%{?_isa} = %{version}-%{release}
Requires:       libglvnd-egl%{?_isa}
Provides:       mesa-libEGL = %{version}-%{release}
Provides:       mesa-libEGL%{?_isa} = %{version}-%{release}
Conflicts:      mesa-libEGL%{?_isa}

%description -n mesa-libEGL-cachyos
Prebuilt Mesa EGL vendor library (libEGL_mesa and GLVND vendor manifest) from
CachyOS's cachyos-v3 repository, repackaged for Fedora.

%package -n mesa-libgbm-cachyos
Summary:        Mesa GBM library from CachyOS
Requires:       (mesa-dri-drivers-cachyos%{?_isa} = %{version}-%{release} if mesa-dri-drivers-cachyos%{?_isa})
Provides:       mesa-libgbm = %{version}-%{release}
Provides:       mesa-libgbm%{?_isa} = %{version}-%{release}
Provides:       libgbm = %{version}-%{release}
Provides:       libgbm%{?_isa} = %{version}-%{release}
Conflicts:      mesa-libgbm%{?_isa}

%description -n mesa-libgbm-cachyos
Prebuilt Mesa Generic Buffer Management (GBM) library from CachyOS's
cachyos-v3 repository, patched to search Fedora's architecture-specific
GBM backend directory.

%package -n mesa-libOpenCL-cachyos
Summary:        Mesa Rusticl OpenCL driver from CachyOS
Requires:       opencl-filesystem
Requires:       (ocl-icd%{?_isa} or OpenCL-ICD-Loader%{?_isa})
Requires:       libclc-spirv
Provides:       mesa-libOpenCL = %{version}-%{release}
Provides:       mesa-libOpenCL%{?_isa} = %{version}-%{release}
Conflicts:      mesa-libOpenCL%{?_isa}

%description -n mesa-libOpenCL-cachyos
Prebuilt Mesa Rusticl OpenCL ICD from CachyOS's cachyos-v3 repository,
repackaged for Fedora with /usr/share/clc symlinks to Fedora's libclc-spirv.

%package -n mesa-vulkan-drivers-cachyos
Summary:        Mesa Vulkan drivers from CachyOS (x86-64-v3 binaries)
Requires:       vulkan-loader%{?_isa}
Requires:       mesa-filesystem%{?_isa}
Provides:       mesa-vulkan-drivers = %{version}-%{release}
Provides:       mesa-vulkan-drivers%{?_isa} = %{version}-%{release}
Conflicts:      mesa-vulkan-drivers%{?_isa}
Conflicts:      mesa-vulkan-drivers-freeworld%{?_isa}

%description -n mesa-vulkan-drivers-cachyos
Prebuilt Mesa Vulkan drivers from CachyOS's cachyos-v3 repository, repackaged
for Fedora rather than compiled from source. Requires an x86-64-v3 (AVX2)
capable CPU for both 64-bit and 32-bit packages.

Replaces Fedora's mesa-vulkan-drivers and RPM Fusion's
mesa-vulkan-drivers-freeworld. Includes the asahi, broadcom, dzn, freedreno,
intel, intel_hasvk, lavapipe (swrast), nouveau, panfrost, powervr, radeon,
and virtio Vulkan drivers along with the Mesa device-select implicit layer.

%prep
set -e
%setup -q -c -T
(cd %{_sourcedir} && sha256sum --strict --check %{SOURCE0})
mkdir -p common drivers
# Arch-independent files always come from the 64-bit packages (multilib-identical).
tar --force-local --zstd -xf %{SOURCE1} -C common usr/share/drirc.d usr/share/glvnd usr/share/licenses
tar --force-local --zstd -xf %{SOURCE2} -C common usr/share/vulkan/implicit_layer.d
tar --force-local --zstd -xf %{SOURCE3} -C common etc/OpenCL
for d in %{drivers}; do
  tar --force-local --zstd -xf %{_sourcedir}/vulkan-$d-%{evr64}-%{pkgsfx} -C common --wildcards 'usr/share/*'
done
%ifarch x86_64
tar --force-local --zstd -xf %{SOURCE1} -C drivers usr/lib
tar --force-local --zstd -xf %{SOURCE3} -C drivers usr/lib
for d in mesa-implicit-layers %{drivers}; do
  tar --force-local --zstd -xf %{_sourcedir}/vulkan-$d-%{evr64}-%{pkgsfx} -C drivers usr/lib
done
%else
tar --force-local --zstd -xf %{SOURCE42} -C drivers usr/lib32
tar --force-local --zstd -xf %{SOURCE43} -C drivers usr/lib32
for d in mesa-implicit-layers %{drivers}; do
  tar --force-local --zstd -xf %{_sourcedir}/lib32-vulkan-$d-%{evr32}-%{pkgsfx} -C drivers usr/lib32
done
%endif

%build
gcc %{optflags} -shared -fPIC -fvisibility=hidden \
    -Wall -Wextra -Werror \
    -Wl,-z,relro,-z,now -Wl,--strip-all \
    %{SOURCE50} -o libVkLayer_cachyos_anv_external_noccs.so

%install
set -e
L=drivers/%{cachy_libdir}
# Overwrite the single NUL-terminated string OLD in FILE with NEW, padded with NULs.
patch_str() {
  f=$1; old=$2; new=$3
  test "$(grep -obaF -- "$old" "$f" | wc -l)" = 1
  test "${#new}" -le "${#old}"
  off=$(grep -obaF -- "$old" "$f" | cut -d: -f1)
  size=$(stat -c %s "$f")
  { printf '%s' "$new"; head -c $(( ${#old} - ${#new} )) /dev/zero; } | dd of="$f" bs=1 seek="$off" conv=notrunc status=none
  test "$(stat -c %s "$f")" = "$size"
  ! grep -qaF -- "$old" "$f"
}
install -d %{buildroot}%{_libdir}/dri %{buildroot}%{_libdir}/gbm \
  %{buildroot}%{_datadir}/vulkan/icd.d %{buildroot}%{_datadir}/vulkan/implicit_layer.d \
  %{buildroot}%{_datadir}/drirc.d %{buildroot}%{_datadir}/glvnd/egl_vendor.d \
  %{buildroot}%{_sysconfdir}/OpenCL/vendors \
  %{buildroot}%{_datadir}/clc/spirv64-unknown-unknown %{buildroot}%{_datadir}/clc/spirv32-unknown-unknown

gallium=$(cd "$L" && ls libgallium-*.so)
test "$(echo "$gallium" | wc -l)" = 1
install -m 0755 "$L/$gallium" %{buildroot}%{_libdir}/
# Fedora 45 has libsensors.so.4 (lm_sensors 3.6.0); only GALLIUM_HUD sensors use it.
patch_str %{buildroot}%{_libdir}/$gallium libsensors.so.5 libsensors.so.4
cp -a "$L"/dri/. %{buildroot}%{_libdir}/dri/
install -m 0755 "$L"/gbm/dri_gbm.so %{buildroot}%{_libdir}/gbm/
cp -a "$L"/libGLX_mesa.so.0 "$L"/libGLX_mesa.so.0.0.0 "$L"/libEGL_mesa.so.0 "$L"/libEGL_mesa.so.0.0.0 \
  "$L"/libgbm.so.1 "$L"/libgbm.so.1.0.0 "$L"/libRusticlOpenCL.so.1 "$L"/libRusticlOpenCL.so.1.0.0 \
  %{buildroot}%{_libdir}/
# Point libgbm's compiled-in Arch backend dir at Fedora's %%{_libdir}/gbm.
%ifarch x86_64
patch_str %{buildroot}%{_libdir}/libgbm.so.1.0.0 /usr/lib/gbm /lib64/gbm
%else
patch_str %{buildroot}%{_libdir}/libgbm.so.1.0.0 /usr/lib32/gbm /usr/lib/gbm
%endif
ln -s libGLX_mesa.so.0 %{buildroot}%{_libdir}/libGLX_system.so.0
install -m 0644 common/usr/share/glvnd/egl_vendor.d/50_mesa.json %{buildroot}%{_datadir}/glvnd/egl_vendor.d/
install -m 0644 common/etc/OpenCL/vendors/rusticl.icd %{buildroot}%{_sysconfdir}/OpenCL/vendors/
llvm_major=$(grep -ao 'libLLVM\.so\.[0-9][0-9]*' "$L"/libRusticlOpenCL.so.1.0.0 | head -n1 | sed 's/.*\.so\.//')
test -n "$llvm_major"
for t in spirv64 spirv32; do
  ln -s /usr/lib/clang/$llvm_major/lib/$t-unknown-unknown/libclc.spv %{buildroot}%{_datadir}/clc/$t-unknown-unknown/libclc.spv
done

install -m 0755 "$L"/libvulkan_*.so \
  "$L"/libVkLayer_MESA_device_select.so %{buildroot}%{_libdir}/
for json in common/usr/share/vulkan/icd.d/*_icd.json; do
  lib=$(sed -n 's|.*"library_path": *"\([^"/]*\)".*|\1|p' "$json")
  test -n "$lib"
  test -e "%{buildroot}%{_libdir}/$lib"
  out=%{buildroot}%{_datadir}/vulkan/icd.d/$(basename "$json" .json).%{icd_arch}.json
  sed 's|^\( *\)"library_path": *"[^"]*"|\1"library_arch": "%{lib_arch}",\n\1"library_path": "%{_libdir}/'"$lib"'"|' "$json" > "$out"
  grep -q "\"library_path\": \"%{_libdir}/$lib\"" "$out"
done
test "$(ls %{buildroot}%{_libdir}/libvulkan_*.so | wc -l)" = "$(ls %{buildroot}%{_datadir}/vulkan/icd.d/*.json | wc -l)"
install -m 0644 common/usr/share/vulkan/implicit_layer.d/VkLayer_MESA_device_select.json %{buildroot}%{_datadir}/vulkan/implicit_layer.d/
install -m 0755 libVkLayer_cachyos_anv_external_noccs.so %{buildroot}%{_libdir}/
install -m 0644 %{SOURCE51} %{buildroot}%{_datadir}/vulkan/implicit_layer.d/

install -m 0644 common/usr/share/drirc.d/*.conf %{buildroot}%{_datadir}/drirc.d/
install -m 0644 common/usr/share/licenses/mesa/license.rst license.rst

%files

%files -n mesa-dri-drivers-cachyos
%license license.rst
%{_libdir}/libgallium-*.so
%{_libdir}/dri/*_dri.so
%{_libdir}/dri/*_drv_video.so
%dir %{_libdir}/gbm
%{_libdir}/gbm/dri_gbm.so
%{_datadir}/drirc.d/00-asahi-defaults.conf
%{_datadir}/drirc.d/00-crocus-defaults.conf
%{_datadir}/drirc.d/00-d3d12-defaults.conf
%{_datadir}/drirc.d/00-iris-defaults.conf
%{_datadir}/drirc.d/00-mesa-defaults.conf
%{_datadir}/drirc.d/00-msm-defaults.conf
%{_datadir}/drirc.d/00-panfrost-defaults.conf
%{_datadir}/drirc.d/00-r300-defaults.conf
%{_datadir}/drirc.d/00-r600-defaults.conf
%{_datadir}/drirc.d/00-radeonsi-defaults.conf
%{_datadir}/drirc.d/00-v3d-defaults.conf
%{_datadir}/drirc.d/00-virtio_gpu-defaults.conf
%{_datadir}/drirc.d/00-vmwgfx-defaults.conf
%{_datadir}/drirc.d/00-zink-defaults.conf

%files -n mesa-libGL-cachyos
%license license.rst
%{_libdir}/libGLX_mesa.so.0
%{_libdir}/libGLX_mesa.so.0.0.0
%{_libdir}/libGLX_system.so.0

%files -n mesa-libEGL-cachyos
%license license.rst
%{_libdir}/libEGL_mesa.so.0
%{_libdir}/libEGL_mesa.so.0.0.0
%{_datadir}/glvnd/egl_vendor.d/50_mesa.json

%files -n mesa-libgbm-cachyos
%license license.rst
%{_libdir}/libgbm.so.1
%{_libdir}/libgbm.so.1.0.0

%files -n mesa-libOpenCL-cachyos
%license license.rst
%{_libdir}/libRusticlOpenCL.so.1
%{_libdir}/libRusticlOpenCL.so.1.0.0
%{_sysconfdir}/OpenCL/vendors/rusticl.icd
%dir %{_datadir}/clc
%dir %{_datadir}/clc/spirv64-unknown-unknown
%dir %{_datadir}/clc/spirv32-unknown-unknown
%{_datadir}/clc/spirv64-unknown-unknown/libclc.spv
%{_datadir}/clc/spirv32-unknown-unknown/libclc.spv

%files -n mesa-vulkan-drivers-cachyos
%license license.rst
%{_libdir}/libvulkan_*.so
%{_libdir}/libVkLayer_MESA_device_select.so
%{_libdir}/libVkLayer_cachyos_anv_external_noccs.so
%{_datadir}/vulkan/icd.d/*_icd.%{icd_arch}.json
%{_datadir}/vulkan/implicit_layer.d/VkLayer_MESA_device_select.json
%{_datadir}/vulkan/implicit_layer.d/VkLayer_cachyos_anv_external_noccs.json
%{_datadir}/drirc.d/00-anv-defaults.conf
%{_datadir}/drirc.d/00-dzn-defaults.conf
%{_datadir}/drirc.d/00-hasvk-defaults.conf
%{_datadir}/drirc.d/00-hk-defaults.conf
%{_datadir}/drirc.d/00-lavapipe-defaults.conf
%{_datadir}/drirc.d/00-nvk-defaults.conf
%{_datadir}/drirc.d/00-panvk-defaults.conf
%{_datadir}/drirc.d/00-pvr-defaults.conf
%{_datadir}/drirc.d/00-radv-defaults.conf
%{_datadir}/drirc.d/00-turnip-defaults.conf
%{_datadir}/drirc.d/00-v3dv-defaults.conf
%{_datadir}/drirc.d/00-venus-defaults.conf
%{_datadir}/drirc.d/01-radv-performance.conf

%changelog
* Fri Dec 11 2026 Dawson Hessler <dawson@funkemunky.cc> - 26.3.2-1.1.3
- Ship VK_LAYER_cachyos_anv_external_noccs implicit layer to work around Mesa 26.3 Intel Xe2/Xe3 ANV compressed PAT bug on external DMA-BUF buffers

* Thu Dec 10 2026 Dawson Hessler <dawson@funkemunky.cc> - 26.3.2-1.1.2
- Package all CachyOS Mesa runtime components (GL, EGL, GBM, DRI/VA, OpenCL, Vulkan)

* Thu Dec 10 2026 Dawson Hessler <dawson@funkemunky.cc> - 26.3.2-1.1.1
- Initial package of CachyOS 3:26.3.2 Vulkan drivers
