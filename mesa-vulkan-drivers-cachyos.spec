# Repackages CachyOS's prebuilt Mesa Vulkan drivers (cachyos-v3 repo) for Fedora.
# scripts/update.py rewrites the five %%global version fields below and SHA256SUMS.
%global cachyos_epoch 3
%global cachyos_version 26.3.2
%global cachyos_release 1
%global lib32_release 1
%global spec_release 1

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

Name:           mesa-vulkan-drivers-cachyos
Version:        %{cachyos_version}
Release:        %{cachyos_release}.%{lib32_release}.%{spec_release}%{?dist}
Summary:        Mesa Vulkan drivers from CachyOS (x86-64-v3 binaries)
License:        MIT AND BSD-3-Clause AND SGI-B-2.0
URL:            https://cachyos.org/
ExclusiveArch:  x86_64 %{ix86}

Source0:        SHA256SUMS
Source1:        %{cachyos_repo}/mesa-%{evr64}-%{pkgsfx}
Source2:        %{cachyos_repo}/vulkan-mesa-implicit-layers-%{evr64}-%{pkgsfx}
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

BuildRequires:  tar
BuildRequires:  zstd
BuildRequires:  coreutils
BuildRequires:  sed
BuildRequires:  grep
Requires:       vulkan-loader%{?_isa}
Requires:       mesa-filesystem%{?_isa}
Provides:       mesa-vulkan-drivers = %{version}-%{release}
Provides:       mesa-vulkan-drivers%{?_isa} = %{version}-%{release}
Conflicts:      mesa-vulkan-drivers%{?_isa}
Conflicts:      mesa-vulkan-drivers-freeworld%{?_isa}

%description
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
# Shared (arch-independent) files always come from the 64-bit packages so the
# x86_64 and i686 RPMs contain byte-identical copies (multilib requirement).
tar --zstd -xf %{SOURCE1} -C common usr/share/drirc.d
tar --zstd -xf %{SOURCE2} -C common usr/share/vulkan/implicit_layer.d usr/share/licenses
for d in %{drivers}; do
  tar --zstd -xf %{_sourcedir}/vulkan-$d-%{evr64}-%{pkgsfx} -C common --wildcards 'usr/share/*'
done
for d in mesa-implicit-layers %{drivers}; do
%ifarch x86_64
  tar --zstd -xf %{_sourcedir}/vulkan-$d-%{evr64}-%{pkgsfx} -C drivers usr/lib
%else
  tar --zstd -xf %{_sourcedir}/lib32-vulkan-$d-%{evr32}-%{pkgsfx} -C drivers usr/lib32
%endif
done

%build

%install
set -e
install -d %{buildroot}%{_libdir} %{buildroot}%{_datadir}/vulkan/icd.d \
  %{buildroot}%{_datadir}/vulkan/implicit_layer.d %{buildroot}%{_datadir}/drirc.d
install -m 0755 drivers/%{cachy_libdir}/libvulkan_*.so \
  drivers/%{cachy_libdir}/libVkLayer_MESA_device_select.so %{buildroot}%{_libdir}/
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
for f in anv dzn hasvk hk lavapipe nvk panvk pvr radv turnip v3dv venus; do
  install -m 0644 common/usr/share/drirc.d/00-$f-defaults.conf %{buildroot}%{_datadir}/drirc.d/
done
install -m 0644 common/usr/share/drirc.d/01-radv-performance.conf %{buildroot}%{_datadir}/drirc.d/
install -m 0644 common/usr/share/licenses/vulkan-mesa-implicit-layers/license.rst license.rst

%files
%license license.rst
%{_libdir}/libvulkan_*.so
%{_libdir}/libVkLayer_MESA_device_select.so
%{_datadir}/vulkan/icd.d/*_icd.%{icd_arch}.json
%{_datadir}/vulkan/implicit_layer.d/VkLayer_MESA_device_select.json
%{_datadir}/drirc.d/*.conf

%changelog
* Thu Dec 10 2026 Dawson Hessler <dawson@funkemunky.cc> - 26.3.2-1.1.1
- Initial package of CachyOS 3:26.3.2 Vulkan drivers
