// The unit's storage (see Imx6Storage.h).
#include "platform/imx6/system/Imx6Storage.h"

#include "base/os/File.h"
#include "base/os/Process.h"
#include "platform/imx6/Settings.h"

#include <unistd.h>

#include <filesystem>

#ifndef APP_NAME
#define APP_NAME "app"
#endif

namespace platform::imx6
{
std::string appId(const std::string& fallback)
{
    const auto id = base::os::environment("BOOTMENU_APP_ID");
    if (! id || id->empty() || *id == "." || *id == ".." || id->find('/') != std::string::npos)
        return fallback;
    return *id;
}

Imx6Storage::Imx6Storage(const hal::PlatformSettings& settings)
{
    const auto id = appId(APP_NAME);
    paths_.data = setting(settings, "data_dir", "/root/data/" + id);
    paths_.config = paths_.data + "/config";
    paths_.cache = paths_.data + "/cache";
    paths_.logs = paths_.data + "/logs";
    paths_.temp = "/tmp/" + id; // tmpfs
    std::error_code ec;
    for (const auto* dir : {&paths_.data, &paths_.config, &paths_.cache, &paths_.logs, &paths_.temp})
        std::filesystem::create_directories(*dir, ec);
}

void Imx6Storage::syncAll() noexcept
{
    ::sync();
}

base::Result<void> Imx6Storage::setStickWritable(bool writable)
{
    return base::os::setMountWritable(base::os::environment("BOOTMENU_STICK").value_or(""), writable);
}
} // namespace platform::imx6
