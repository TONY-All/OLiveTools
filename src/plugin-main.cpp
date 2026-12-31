#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>

#include <QDockWidget>
#include <QMainWindow>
#include <QPointer>

#include "ui/bili_live_dock.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("olivetools", "zh-CN")

namespace {
constexpr const char *kDockId = "olivetools_bilibili_live_dock";
QPointer<olivetools::BiliLiveDock> g_dockWidget;
} // namespace

const char *obs_module_name(void)
{
    return obs_module_text("PluginName");
}

const char *obs_module_description(void)
{
    return obs_module_text("PluginDescription");
}

bool obs_module_load(void)
{
    blog(LOG_INFO, "[OLiveTools] Plugin loaded (version %s)", OLIVETOOLS_VERSION);

    auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    if (!mainWindow) {
        blog(LOG_ERROR, "[OLiveTools] Failed to obtain OBS main window");
        return false;
    }

    char *configPathRaw = obs_module_config_path("config.json");
    QString configPath;
    if (configPathRaw) {
        configPath = QString::fromUtf8(configPathRaw);
        bfree(configPathRaw);
    }

    g_dockWidget = new olivetools::BiliLiveDock(configPath, mainWindow);

#if LIBOBS_API_VER >= MAKE_SEMANTIC_VERSION(30, 0, 0)
    if (!obs_frontend_add_dock_by_id(kDockId, obs_module_text("DockTitle"), g_dockWidget)) {
        blog(LOG_ERROR, "[OLiveTools] Failed to register OBS dock");
        delete g_dockWidget;
        g_dockWidget = nullptr;
        return false;
    }
#else
    auto *dock = new QDockWidget(QString::fromUtf8(obs_module_text("DockTitle")), mainWindow);
    dock->setObjectName(QString::fromUtf8(kDockId));
    dock->setWidget(g_dockWidget);
    obs_frontend_add_dock(dock);
#endif

    return true;
}

void obs_module_unload(void)
{
#if LIBOBS_API_VER >= MAKE_SEMANTIC_VERSION(30, 0, 0)
    obs_frontend_remove_dock(kDockId);
#endif
    g_dockWidget = nullptr;
    blog(LOG_INFO, "[OLiveTools] Plugin unloaded");
}
