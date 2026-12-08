// Read-only Level Zero diagnostics for GSD-12043; no device allocations.
#if __has_include(<level_zero/ze_api.h>)
#include <level_zero/ze_api.h>
#include <level_zero/zes_api.h>
#else
#include <ze_api.h>
#include <zes_api.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

struct L0Error : std::runtime_error {
  ze_result_t Result;
  L0Error(const char *Call, ze_result_t Result)
      : std::runtime_error(Call), Result(Result) {}
};

static void check(ze_result_t Result, const char *Call) {
  if (Result != ZE_RESULT_SUCCESS)
    throw L0Error(Call, Result);
}

#define CHECK(Call) check(Call, #Call)

int main(int argc, char **argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  try {
    const std::string Mode = argc == 1 ? "legacy" : argv[1];
    if (argc > 2 || (Mode != "legacy" && Mode != "standalone"))
      throw std::invalid_argument("usage: l0_probe [legacy|standalone]");
    const bool Legacy = Mode == "legacy";
    if (setenv("ZES_ENABLE_SYSMAN", Legacy ? "1" : "0", 1) != 0)
      throw std::runtime_error("cannot set ZES_ENABLE_SYSMAN");
    std::cout << "SYSMAN_MODE " << Mode << '\n';
    CHECK(zeInit(ZE_INIT_FLAG_GPU_ONLY));
    uint32_t DriverCount = 0;
    CHECK(zeDriverGet(&DriverCount, nullptr));
    std::vector<ze_driver_handle_t> Drivers(DriverCount);
    if (DriverCount)
      CHECK(zeDriverGet(&DriverCount, Drivers.data()));
    Drivers.resize(DriverCount);

    std::vector<zes_driver_handle_t> SysmanDrivers;
    if (!Legacy) {
      CHECK(zesInit(0));
      uint32_t Count = 0;
      CHECK(zesDriverGet(&Count, nullptr));
      SysmanDrivers.resize(Count);
      if (Count)
        CHECK(zesDriverGet(&Count, SysmanDrivers.data()));
      SysmanDrivers.resize(Count);
      if (SysmanDrivers.empty()) {
        std::cout << "RESULT UNSUPPORTED no standalone Sysman drivers\n";
        return 77;
      }
    }

    size_t GpuCount = 0;
    bool HasModules = true;
    for (auto Driver : Drivers) {
      ze_api_version_t ApiVersion{};
      CHECK(zeDriverGetApiVersion(Driver, &ApiVersion));
      ze_driver_properties_t DriverProperties{};
      DriverProperties.stype = ZE_STRUCTURE_TYPE_DRIVER_PROPERTIES;
      CHECK(zeDriverGetProperties(Driver, &DriverProperties));
      std::cout << "DRIVER api=" << ZE_MAJOR_VERSION(ApiVersion) << '.'
                << ZE_MINOR_VERSION(ApiVersion)
                << " driverVersion=" << DriverProperties.driverVersion << '\n';
      uint32_t ExtensionCount = 0;
      CHECK(zeDriverGetExtensionProperties(Driver, &ExtensionCount, nullptr));
      std::vector<ze_driver_extension_properties_t> Extensions(ExtensionCount);
      if (ExtensionCount)
        CHECK(zeDriverGetExtensionProperties(Driver, &ExtensionCount,
                                             Extensions.data()));
      Extensions.resize(ExtensionCount);
      constexpr const char *UsableMemoryExtension =
          "ZE_extension_device_usablemem_size_properties";
      bool CoreMemory = false;
      for (const auto &Extension : Extensions) {
        if (std::strcmp(Extension.name, UsableMemoryExtension) == 0) {
          std::cout << UsableMemoryExtension << " version=" << Extension.version
                    << '\n';
          CoreMemory = Extension.version >= ZE_MAKE_VERSION(1, 0);
        }
      }
      std::cout << "CORE_USABLE_MEMORY advertised=" << CoreMemory << '\n';

      uint32_t DeviceCount = 0;
      CHECK(zeDeviceGet(Driver, &DeviceCount, nullptr));
      std::vector<ze_device_handle_t> Devices(DeviceCount);
      if (DeviceCount)
        CHECK(zeDeviceGet(Driver, &DeviceCount, Devices.data()));
      Devices.resize(DeviceCount);
      for (auto Device : Devices) {
        ze_device_properties_t Properties{};
        Properties.stype = ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES;
        CHECK(zeDeviceGetProperties(Device, &Properties));
        if (Properties.type != ZE_DEVICE_TYPE_GPU)
          continue;
        std::cout << "DEVICE " << GpuCount++ << " " << Properties.name
                  << " core_handle=" << Device << " flags=" << Properties.flags
                  << " raw_core_subdeviceId=" << Properties.subdeviceId << '\n';
        uint32_t SubdeviceCount = 0;
        CHECK(zeDeviceGetSubDevices(Device, &SubdeviceCount, nullptr));
        ze_pci_ext_properties_t Pci{};
        Pci.stype = ZE_STRUCTURE_TYPE_PCI_EXT_PROPERTIES;
        CHECK(zeDevicePciGetPropertiesExt(Device, &Pci));
        std::printf("  PCI=%04x:%02x:%02x.%x subdevices=%u\n",
                    Pci.address.domain, Pci.address.bus, Pci.address.device,
                    Pci.address.function, SubdeviceCount);
#ifdef ZE_DEVICE_USABLEMEM_SIZE_PROPERTIES_EXT_NAME
        if (CoreMemory) {
          ze_device_usablemem_size_ext_properties_t Usable{};
          Usable.stype = ZE_STRUCTURE_TYPE_DEVICE_USABLEMEM_SIZE_EXT_PROPERTIES;
          Properties.pNext = &Usable;
          CHECK(zeDeviceGetProperties(Device, &Properties));
          std::cout << "  CORE_QUERY free_bytes=" << Usable.currUsableMemSize
                    << '\n';
          Properties.pNext = nullptr;
        }
#else
        if (CoreMemory)
          std::cout << "  CORE_QUERY unavailable in these build headers\n";
#endif

        auto SysmanDevice = reinterpret_cast<zes_device_handle_t>(Device);
        if (!Legacy) {
          SysmanDevice = nullptr;
          zes_uuid_t Uuid{};
          std::memcpy(&Uuid, &Properties.uuid, sizeof(Uuid));
          ze_bool_t OnSubdevice = false;
          uint32_t SubdeviceId = 0;
          for (auto SysmanDriver : SysmanDrivers) {
            auto Result = zesDriverGetDeviceByUuidExp(
                SysmanDriver, Uuid, &SysmanDevice, &OnSubdevice, &SubdeviceId);
            if (Result == ZE_RESULT_SUCCESS)
              break;
            SysmanDevice = nullptr;
            if (Result != ZE_RESULT_ERROR_INVALID_ARGUMENT &&
                Result != ZE_RESULT_ERROR_UNSUPPORTED_FEATURE)
              check(Result, "zesDriverGetDeviceByUuidExp");
          }
          if (!SysmanDevice)
            throw std::runtime_error("no Sysman UUID mapping for this GPU");
          std::cout << "  UUID_MAPPING onSubdevice=" << bool(OnSubdevice)
                    << " raw_subdeviceId=" << SubdeviceId << '\n';
        }
        std::cout << "  SYSMAN_HANDLE " << SysmanDevice << '\n';
        uint32_t ModuleCount = 0;
        CHECK(zesDeviceEnumMemoryModules(SysmanDevice, &ModuleCount, nullptr));
        std::vector<zes_mem_handle_t> Modules(ModuleCount);
        if (ModuleCount)
          CHECK(zesDeviceEnumMemoryModules(SysmanDevice, &ModuleCount,
                                           Modules.data()));
        Modules.resize(ModuleCount);
        HasModules &= !Modules.empty();
        for (auto Module : Modules) {
          zes_mem_properties_t Memory{};
          Memory.stype = ZES_STRUCTURE_TYPE_MEM_PROPERTIES;
          CHECK(zesMemoryGetProperties(Module, &Memory));
          zes_mem_state_t State{};
          State.stype = ZES_STRUCTURE_TYPE_MEM_STATE;
          CHECK(zesMemoryGetState(Module, &State));
          std::cout << "  MODULE onSubdevice=" << bool(Memory.onSubdevice)
                    << " raw_subdeviceId=" << Memory.subdeviceId
                    << " free_bytes=" << State.free
                    << " size_bytes=" << State.size
                    << (Memory.onSubdevice ? ""
                                           : " (unscoped; ID is not valid)")
                    << '\n';
        }
      }
    }
    if (!GpuCount)
      throw std::runtime_error("no Level Zero GPUs");
    if (!HasModules) {
      std::cout << "RESULT UNSUPPORTED Sysman memory modules missing\n";
      return 77;
    }
    std::cout << "RESULT PROBE topology collected; allocation accounting not "
                 "tested\n";
    return 0;
  } catch (const L0Error &Error) {
    const bool Unsupported =
        Error.Result == ZE_RESULT_ERROR_UNSUPPORTED_FEATURE ||
        Error.Result == ZE_RESULT_ERROR_UNSUPPORTED_VERSION;
    std::printf("RESULT %s %s returned 0x%x\n",
                Unsupported ? "UNSUPPORTED" : "ERROR", Error.what(),
                static_cast<unsigned>(Error.Result));
    return Unsupported ? 77 : 2;
  } catch (const std::exception &Error) {
    std::cout << "RESULT ERROR " << Error.what() << '\n';
    return 2;
  }
}
