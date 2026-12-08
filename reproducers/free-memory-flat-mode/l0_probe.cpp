#include <cstdio>
#include <cstring>
#include <vector>
#include <level_zero/ze_api.h>
#include <level_zero/zes_api.h>

int main() {
  zeInit(0);
  zesInit(0);
  uint32_t nd = 0;
  zeDriverGet(&nd, nullptr);
  std::vector<ze_driver_handle_t> drivers(nd);
  zeDriverGet(&nd, drivers.data());
  uint32_t nzd = 0;
  zesDriverGet(&nzd, nullptr);
  std::vector<zes_driver_handle_t> zdrivers(nzd);
  zesDriverGet(&nzd, zdrivers.data());
  printf("ze drivers=%u zes drivers=%u\n", nd, nzd);
  for (auto drv : drivers) {
    zes_driver_handle_t zdrv = zdrivers.at(0);
    uint32_t ne = 0;
    zeDriverGetExtensionProperties(drv, &ne, nullptr);
    std::vector<ze_driver_extension_properties_t> ext(ne);
    zeDriverGetExtensionProperties(drv, &ne, ext.data());
    bool has = false;
    for (auto &e : ext)
      if (!strcmp(e.name, ZE_DEVICE_USABLEMEM_SIZE_PROPERTIES_EXT_NAME)) {
        has = true;
        printf("%s version 0x%x\n", e.name, e.version);
      }
    if (!has)
      printf("%s NOT supported\n", ZE_DEVICE_USABLEMEM_SIZE_PROPERTIES_EXT_NAME);

    uint32_t ndev = 0;
    zeDeviceGet(drv, &ndev, nullptr);
    std::vector<ze_device_handle_t> devs(ndev);
    zeDeviceGet(drv, &ndev, devs.data());
    for (uint32_t i = 0; i < ndev; i++) {
      ze_device_properties_t p{ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES};
      zeDeviceGetProperties(devs[i], &p);
      zes_uuid_t uuid;
      memcpy(&uuid, &p.uuid, sizeof(uuid));
      zes_device_handle_t zes = nullptr;
      ze_bool_t onSub = 0;
      uint32_t subId = 0;
      ze_result_t r = zesDriverGetDeviceByUuidExp(zdrv, uuid, &zes, &onSub, &subId);
      printf("dev %u: %s flags=0x%x subdeviceId=%u | zesByUuid r=0x%x zesDevice=%p onSubdevice=%d subId=%u\n",
             i, p.name, p.flags, p.subdeviceId, r, (void *)zes, onSub, subId);
      uint32_t nm = 0;
      zesDeviceEnumMemoryModules(zes, &nm, nullptr);
      std::vector<zes_mem_handle_t> mems(nm);
      zesDeviceEnumMemoryModules(zes, &nm, mems.data());
      for (auto m : mems) {
        zes_mem_properties_t mp{ZES_STRUCTURE_TYPE_MEM_PROPERTIES};
        zesMemoryGetProperties(m, &mp);
        zes_mem_state_t ms{ZES_STRUCTURE_TYPE_MEM_STATE};
        zesMemoryGetState(m, &ms);
        printf("   module onSubdevice=%d subdeviceId=%u free=%lu size=%lu\n",
               mp.onSubdevice, mp.subdeviceId, ms.free, ms.size);
      }
    }
  }
}
