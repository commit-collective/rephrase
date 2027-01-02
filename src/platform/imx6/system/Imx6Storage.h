// The unit's storage (freesp16 v2 platform/imx6/system): the app's folder on the data volume, /root/data/<id>, which
// the boot menu binds to <stick>/<id>-data/<id>/ (github.com/freesp16/bootmenu, docs/apps.md), so nothing is written
// to the instrument's internal memory. <id> is the boot menu's id for the program file (BOOTMENU_APP_ID: its name on
// the stick without .bin/.elf/.app/.enc), else the app's name.
//
// Settings: data_dir=<dir> (default /root/data/<id>).
#pragma once

#include "hal/Platform.h"

#include <string>

namespace platform::imx6
{
// The app's id: BOOTMENU_APP_ID when it is a plain folder name, else `fallback`.
std::string appId(const std::string& fallback);

class Imx6Storage final : public hal::Storage
{
public:
    explicit Imx6Storage(const hal::PlatformSettings& settings);
    hal::StoragePaths paths() const override { return paths_; }
    void syncAll() noexcept override;
    base::Result<void> setStickWritable(bool writable) override;

private:
    hal::StoragePaths paths_;
};
} // namespace platform::imx6
