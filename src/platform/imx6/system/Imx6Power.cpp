// The unit's power (see Imx6Power.h).
#include "platform/imx6/system/Imx6Power.h"

#include "platform/imx6/io/PanelLink.h"

namespace platform::imx6
{
void Imx6Power::muteOutputs(bool on) noexcept
{
    if (panel_ != nullptr)
        panel_->hardMute(on);
}
} // namespace platform::imx6
