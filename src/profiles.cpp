#include "profiles.h"

#include "nvml.h"
#include "paths.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QUrl>

#include <cmath>

namespace {

QVariantMap option(const QVariant &value, const QString &label, const QString &text = {})
{
    return {{"value", value}, {"label", label}, {"text", text}};
}

struct Entry {
    QVariantMap map;

    Entry(const char *key, const QString &title, const QString &text)
    {
        // Names must not be split at the end of a line
        QString whole = text;
        whole.replace("G-SYNC", QStringLiteral("G\u2011SYNC"))
            .replace("V-Sync", QStringLiteral("V\u2011Sync"));
        map = {{"key", key}, {"title", title}, {"text", whole}, {"available", true},
               {"reason", ""}, {"globalOnly", false}, {"launch", false},
               {"session", false}};
    }
    Entry &choice(const QVariantList &options)
    {
        map["type"] = "choice";
        map["options"] = options;
        map["default"] = options.first().toMap()["value"];
        return *this;
    }
    Entry &slider(int from, int to, int step, const QString &off, const QString &unit)
    {
        map["type"] = "slider";
        map["from"] = from;
        map["to"] = to;
        map["step"] = step;
        map["off"] = off;
        map["unit"] = unit;
        map["default"] = 0;
        return *this;
    }
    // An environment variable. A game only gets it through the launch command ...
    Entry &launch() { map["launch"] = true; return *this; }
    // ... or from the session, if no other program cares about it
    Entry &session() { map["session"] = true; return *this; }
    Entry &globalOnly() { map["globalOnly"] = true; return *this; }
    // Or else the reason, and a few words of it for the table
    Entry &unless(bool available, const QString &reason, const QString &hint)
    {
        map["available"] = available;
        map["reason"] = available ? QString() : reason;
        map["hint"] = hint;
        return *this;
    }
};

QVariantList onOff(const QString &app)
{
    return {option("app", app), option("on", "On"), option("off", "Off")};
}

QVariantList scales(const QStringList &values, const QString &unit)
{
    QVariantList list {option("off", "Off")};
    for (const QString &value : values)
        list << option(value, value + unit);
    return list;
}

// Size of the rendered picture in relation to the display, for each side
double renderScale(const QString &dsr, const QString &imageScaling)
{
    // The usual steps are fractions, the names are rounded
    static const QMap<QString, double> kExact {{"77", 1 / 1.3}, {"67", 1 / 1.5}, {"59", 1 / 1.7}, {"1.78", 4 / 3.0}};
    if (imageScaling != "off")
        return kExact.value(imageScaling, imageScaling.toDouble() / 100);
    return dsr == "off" ? 1 : kExact.value(dsr, std::sqrt(dsr.toDouble()));
}

QString yieldMode(const QString &value)
{
    if (value == "usleep") return "USLEEP";
    if (value == "nothing") return "NOTHING";
    return "SCHED_YIELD";
}

bool write(const QString &path, const QByteArray &data, QString *error)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
        return true;
    *error = QStringLiteral("%1 could not be written: %2").arg(path, file.errorString());
    return false;
}

QString environmentFile(QString profile)
{
    return paths::config() + "/env/" + profile.replace(':', '-').replace('/', '-') + ".env";
}

QString driverProfileFile()
{
    return QDir::homePath() + "/.nv/nvidia-application-profiles-rc.d/60-nvapp";
}

QString sessionFile() { return paths::xdgConfig() + "/environment.d/60-nvapp.conf"; }
QString layerDirectory() { return paths::xdgData() + "/nvapp/layer"; }
QString cudaLibrary() { return paths::xdgData() + "/nvapp/libnvapp-cuda.so"; }
QString manifestFile(const char *arch)
{
    return paths::xdgData() + "/vulkan/implicit_layer.d/nvapp." + arch + ".json";
}

} // namespace

Profiles::Profiles(const Computer &computer, QObject *parent) : QObject(parent), m_computer(computer)
{
    QVariantList cards {option("auto", "Application-controlled")};
    for (const Computer::Card &card : computer.cards)
        cards << option(card.uuid, card.name);
    const QString oneCard = computer.cards.isEmpty()
                                ? QStringLiteral("No NVIDIA graphics card was found.")
                                : computer.cards.first().name + " is the only NVIDIA graphics card.";
    const QString noGamescope = "Needs gamescope. Install it with your package manager, then restart nvapp.";

    const auto group = [this](const QString &title, const QList<Entry> &entries) {
        QVariantList list;
        for (const Entry &entry : entries) {
            list << entry.map;
            m_settings[entry.map["key"].toString()] = entry.map;
        }
        m_groups << QVariantMap {{"title", title}, {"settings", list}};
    };

    group("Driver Settings", {
        Entry("lowLatency", "Low Latency Mode",
              "Keeps frames from piling up before the graphics card, so the picture follows your "
              "input sooner. DirectX games also queue frames themselves. That only stops with nvapp-run, or "
              "after the next login if you choose it for all games.")
            .choice({option("off", "Off", "The game decides how many frames it prepares."),
                     option("on", "On", "At most one frame waits for the graphics card."),
                     option("ultra", "Ultra",
                            "Reflex: the driver starts each frame just in time, also in games "
                            "without Reflex support."),
                     option("boost", "Ultra + Boost",
                            "Like Ultra, and the card keeps high clocks when the processor is "
                            "the limit. Uses more power.")})
            .launch().session(),
        Entry("cudaFallback", "CUDA Memory Fallback",
              "CUDA programs get system memory when the graphics card is full, instead of an error. That is much "
              "slower, but they keep running. At most half of the system memory is used, and 2 GB stay free.")
            .choice({option("app", "Prefer no fallback"), option("on", "Prefer fallback")})
            .launch(),
        Entry("dsr", "DSR - Factors",
              "Renders with more pixels than the display has and scales the picture down, for smoother edges. "
              "The game runs inside gamescope. Choose the higher resolution in the game if it does not do so itself. "
              "The factor counts all pixels: 4.00x has twice the width and height.")
            .choice(scales({"1.20", "1.50", "1.78", "2.00", "2.25", "3.00", "4.00"}, "x"))
            .launch()
            .unless(computer.gamescope, noGamescope, "Needs gamescope"),
        Entry("gpuAssignment", "GPU App Assignment",
              "The graphics card for Vulkan, DirectX and CUDA programs. Programs with a choice of their own may "
              "ignore it.")
            .choice(cards)
            .launch()
            .unless(computer.cards.size() > 1, oneCard,
                    computer.cards.isEmpty() ? "Not available" : computer.cards.first().name),
        Entry("imageScaling", "Image Scaling",
              "Renders with fewer pixels for a higher frame rate. NVIDIA Image Scaling enlarges and sharpens the "
              "picture. The game runs inside gamescope. Used instead of DSR if both are on.")
            .choice(scales({"85", "77", "67", "59", "50"}, "%"))
            .launch()
            .unless(computer.gamescope, noGamescope, "Needs gamescope"),
        Entry("fpsLimit", "Max Frame Rate",
              "Cap the Vulkan layer at 10 to 1000 FPS. Type a number for an exact limit. "
              "Off leaves any in-game or Steam limit in place.")
            .slider(9, 1000, 1, "Off", "FPS"),
        Entry("gsync", "Monitor Technology",
              "Fixed Refresh requests no variable refresh in NVIDIA OpenGL games with nvapp-run. "
              "On Wayland, the compositor controls the display. See Display for its current policy.")
            .choice({option("app", "G-SYNC allowed"), option("off", "Fixed Refresh")})
            .launch(),
        Entry("power", "Power Management Mode",
              "Requests a performance boost for this game via VK_NV_low_latency2 on supported swapchains. "
              "It can use more power. This leaves the system PowerMizer policy and clock limits alone.")
            .choice({option("normal", "Normal"), option("max", "Prefer maximum performance")}),
        Entry("vsync", "Vertical Sync",
              "Controls the Vulkan presentation mode. Use 3D app setting lets the game or its launch options decide.")
            .choice({option("app", "Use 3D app setting"), option("on", "On", "No tearing."),
                     option("off", "Off", "Lowest latency, the picture can tear."),
                     option("fast", "Fast", "Only the newest completed frame is shown."),
                     option("adaptive", "Adaptive", "Late frames can be shown without waiting.")}),
    });

    group("Legacy Settings", {
        Entry("anisotropy", "Anisotropic Filtering",
              "Application-controlled keeps the game's choice subject to the filtering limits below. "
              "Off disables anisotropy on standard Vulkan samplers. A fixed level overrides those limits. "
              "OpenGL uses NVIDIA's automatic filtering setting.")
            .choice({option(0, "Application-controlled"), option(1, "Off"), option(2, "2x"),
                     option(4, "4x"), option(8, "8x"), option(16, "16x")}),
        Entry("fxaa", "Antialiasing - FXAA",
              "Allow uses driver FXAA only if it is enabled on the system. Off blocks it. "
              "This affects native OpenGL only. Steam games need nvapp-run.")
            .choice({option("app", "Driver default"), option("on", "Allow if enabled"),
                     option("off", "Off")}).launch(),
        Entry("transparencyAA", "Antialiasing - Transparency",
              "Smooths leaves, fences and hair: surfaces with holes cut out by the shader. Works in Vulkan and "
              "DirectX games while their own multisampling (MSAA) is on, and costs performance there. Restart the "
              "game after a change.")
            .choice({option(0, "Off"), option(2, "2x Supersample"), option(4, "4x Supersample"),
                     option(8, "8x Supersample")}),
        Entry("backgroundFps", "Background Application Max Frame Rate",
              "Limit for Vulkan and DirectX games while you use another window. Saves power and keeps the "
              "computer responsive. Max Frame Rate still applies if it is lower.")
            .slider(9, 1000, 1, "Off", "FPS"),
        Entry("sampleOptimization", "Texture Filtering - Anisotropic Sample Optimization",
              "Limit the game's anisotropy on Vulkan textures without raising lower values. "
              "The lower of this limit and the Quality limit applies. A fixed filtering level takes priority.")
            .choice({option("off", "Off"), option("2x", "2x limit"), option("on", "4x limit"),
                     option("8x", "8x limit")}),
        Entry("lodBias", "Texture Filtering - Mip LOD Bias",
              "Override the game's mip bias on eligible Vulkan textures. Negative values sharpen textures "
              "but may add shimmer. Positive values soften them. Negative LOD Bias can clamp this value.")
            .choice({option("app", "Application-controlled"), option("-2", "-2.0"),
                     option("-1.5", "-1.5"), option("-1", "-1.0"), option("-0.5", "-0.5"),
                     option("0", "0.0"), option("0.5", "+0.5"), option("1", "+1.0"),
                     option("1.5", "+1.5"), option("2", "+2.0")}),
        Entry("negativeLod", "Texture Filtering - Negative LOD Bias",
              "Clamp prevents a negative mip bias on eligible Vulkan texture samplers, reducing shimmer.")
            .choice({option("allow", "Allow"), option("clamp", "Clamp")}),
        Entry("textureQuality", "Texture Filtering - Quality",
              "High quality blends adjacent mip levels unless Trilinear Optimization is on. "
              "Quality keeps the game's filtering. Performance limits anisotropy to 4x and "
              "High performance to 2x on eligible Vulkan textures. A fixed filtering level takes priority.")
            .choice({option("quality", "Quality"), option("highQuality", "High quality"),
                     option("performance", "Performance"),
                     option("highPerformance", "High performance")}),
        Entry("trilinear", "Texture Filtering - Trilinear Optimization",
              "On selects the nearest mip level for eligible Vulkan textures. This can cause visible transitions. "
              "Off leaves mip selection to the game or the Quality setting.")
            .choice({option("off", "Off"), option("on", "On")}),
    });

    group("Image quality", {
        Entry("sharpening", "Image sharpening",
              "The driver sharpens the finished picture. Useful together with a lower render "
              "resolution. OpenGL games ignore it on Wayland.")
            .slider(0, 100, 1, "Off", "%")
            .launch(),
    });

    group("DLSS", {
        Entry("dlssPreset", "DLSS model",
              "Replaces the model that a game uses for DLSS Super Resolution. For Windows games "
              "in Proton.")
            .choice({option("app", "Game setting"),
                     option("latest", "Latest", "Always the newest model of the installed DLSS."),
                     option("k", "Preset K", "Transformer model."),
                     option("j", "Preset J", "Transformer model, a little less stable, sharper."),
                     option("e", "Preset E", "Last model before the transformer, fastest.")})
            .launch().session(),
        Entry("dlssUpgrade", "Newer DLSS files",
              "Lets Proton replace the DLSS files of the game with current ones. Needs "
              "Proton-CachyOS or GE-Proton.")
            .choice({option("app", "Off"), option("on", "On")})
            .launch().session(),
        Entry("dlssIndicator", "DLSS indicator",
              "Shows in the corner of a game which DLSS version and model are active.")
            .choice({option("app", "Game setting"), option("on", "Show"), option("off", "Hide")})
            .launch().session(),
        Entry("smoothMotion", "Smooth Motion",
              "The driver adds a generated frame between two rendered ones.")
            .choice({option("app", "Off"), option("on", "On")})
            .launch()
            .unless(computer.architecture >= Nvml::kArchAda, "Needs a GeForce RTX 40 or newer.", "Needs RTX 40 or newer"),
    });

    group("OpenGL and driver", {
        Entry("threaded", "Threaded optimization",
              "Moves work of the OpenGL driver to a second processor core.")
            .choice(onOff("Driver default"))
            .launch(),
        Entry("glYield", "OpenGL CPU yield",
              "How the driver shares CPU time while it waits. A brief sleep can free CPU time for other "
              "work. Never yield can increase CPU usage.")
            .choice({option("app", "Driver default"), option("usleep", "Sleep briefly"),
                     option("nothing", "Never yield")})
            .launch(),
        Entry("shaderCache", "Shader cache size",
              "Global disk cache for compiled OpenGL shaders. Off disables caching. Size changes "
              "apply to new sessions and may cause shaders to be compiled again.")
            .choice({option("app", "Driver default"), option("off", "Off"),
                     option("1", "1 GB"), option("5", "5 GB"), option("10", "10 GB"),
                     option("20", "20 GB"), option("50", "50 GB"),
                     option("100", "100 GB")})
            .session().globalOnly(),
        Entry("indicator", "Graphics API indicator",
              "Shows graphics API, frame rate and V-Sync state in a corner of the game. OpenGL games ignore it "
              "on Wayland.")
            .choice({option("app", "Off"), option("on", "On")})
            .launch(),
    });

    m_writer.setSingleShot(true);
    m_writer.setInterval(150);
    connect(&m_writer, &QTimer::timeout, this, [this] {
        save();
        if (m_enabled)
            writeFiles();
    });
    load();
    if (m_enabled) {
        // The app may have been updated, and write other files for the same settings
        installLayer();
        m_writer.start();
    }
}

QString Profiles::runCommand() const
{
    const QString installed = QStringLiteral("nvapp-run");
    if (QFileInfo::exists("/usr/bin/" + installed) || QFileInfo::exists("/usr/local/bin/" + installed))
        return installed + " %command%";
    return paths::xdgData() + "/nvapp/" + installed + " %command%";
}

QVariant Profiles::defaultValue(const QString &key) const
{
    return m_settings.value(key).value("default");
}

QVariant Profiles::value(const QString &profile, const QString &key) const
{
    for (const QString &id : {profile, QString(kGlobal)}) {
        const QVariantMap values = m_values.value(id);
        if (const auto it = values.find(key); it != values.end())
            return *it;
    }
    return defaultValue(key);
}

QString Profiles::reference(const QString &profile, const QString &key) const
{
    return m_windows.value(profile).toObject().value(key).toString();
}

bool Profiles::isOwn(const QString &profile, const QString &key) const
{
    return m_values.value(profile).contains(key);
}

int Profiles::ownCount(const QString &profile) const
{
    return int(m_values.value(profile).size());
}

void Profiles::set(const QString &profile, const QString &key, const QVariant &value)
{
    if (!m_settings.contains(key) || !m_settings[key]["available"].toBool()
        || (profile != kGlobal && m_settings[key]["globalOnly"].toBool())
        || ((profile == kGlobal || isOwn(profile, key)) && this->value(profile, key) == value))
        return;
    // For all games the default needs no entry. For one game it does, it may
    // differ from the setting for all.
    if (profile == kGlobal && value == defaultValue(key))
        m_values[profile].remove(key);
    else
        m_values[profile][key] = value;
    touch();
}

void Profiles::reset(const QString &profile, const QString &key)
{
    if (m_values[profile].remove(key))
        touch();
}

void Profiles::resetAll(const QString &profile)
{
    if (m_values.remove(profile))
        touch();
}

QVariantList Profiles::programs() const
{
    QVariantList list;
    for (auto it = m_names.begin(); it != m_names.end(); ++it)
        list << QVariantMap {{"id", it.key()}, {"name", it.value()}};
    return list;
}

QString Profiles::addProgram(const QUrl &file)
{
    const QFileInfo info(file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (info.fileName().isEmpty())
        return {};
    // A link such as /usr/bin/game runs under the name of its target
    const QString name = QFileInfo(info.canonicalFilePath().isEmpty() ? info.filePath()
                                                                      : info.canonicalFilePath())
                             .fileName();
    const QString id = "exe:" + name;
    if (!m_names.contains(id)) {
        m_names[id] = info.completeBaseName();
        touch();
    }
    return id;
}

QString Profiles::browseProgram()
{
    const QString file = QFileDialog::getOpenFileName(nullptr, QStringLiteral("Choose the program file of a game"));
    return file.isEmpty() ? QString() : addProgram(QUrl::fromLocalFile(file));
}

void Profiles::removeProgram(const QString &profile)
{
    m_values.remove(profile);
    if (m_names.remove(profile))
        touch();
}

void Profiles::setMainDisplay(const QString &connector)
{
    if (connector == m_mainDisplay)
        return;
    m_mainDisplay = connector;
    if (m_enabled)
        m_writer.start();
}

void Profiles::setOtherPrograms(const QMap<QString, QStringList> &others)
{
    if (others == m_others)
        return;
    m_others = others;
    if (m_enabled)
        m_writer.start();
}

// What the files have to name, and the profile each of them follows. A program
// with settings of its own keeps them.
QMap<QString, QString> Profiles::targets() const
{
    QMap<QString, QString> targets;
    QSet<QString> own; // the layer ignores upper and lower case
    for (auto it = m_values.begin(); it != m_values.end(); ++it) {
        if (it.key() == kGlobal || it->isEmpty())
            continue;
        targets[it.key()] = it.key();
        own << it.key().toLower();
    }
    for (auto it = m_others.begin(); it != m_others.end(); ++it) {
        if (!targets.contains(it.key()))
            continue;
        for (const QString &program : *it) {
            const QString id = "exe:" + program;
            if (!own.contains(id.toLower()))
                targets[id] = it.key();
        }
    }
    return targets;
}

QStringList Profiles::launchSettings(const QString &profile) const
{
    QStringList titles;
    for (const auto &setting : m_settings) {
        const QString key = setting["key"].toString();
        const QVariant without = setting["session"].toBool() ? value(kGlobal, key) : defaultValue(key);
        if (setting["launch"].toBool() && setting["available"].toBool()
            && value(profile, key) != without)
            titles << setting["title"].toString();
    }
    return titles;
}

void Profiles::touch()
{
    ++m_revision;
    m_writer.start();
    emit changed();
}

void Profiles::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

// ---------------------------------------------------------------------------
// Own file

void Profiles::load()
{
    QFile file(paths::config() + "/settings.json");
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_enabled = root["enabled"].toBool();
    m_windows = root["windowsReference"].toObject();
    const QJsonObject profiles = root["profiles"].toObject();
    for (auto it = profiles.begin(); it != profiles.end(); ++it) {
        const QVariantMap values = it->toObject().toVariantMap();
        for (auto v = values.begin(); v != values.end(); ++v) {
            if (!m_settings.contains(v.key()))
                continue;
            // JSON only knows floating point numbers
            const bool number = defaultValue(v.key()).typeId() == QMetaType::Int;
            m_values[it.key()][v.key()] = number ? QVariant(v->toInt()) : *v;
        }
    }
    const QJsonObject names = root["programs"].toObject();
    for (auto it = names.begin(); it != names.end(); ++it)
        m_names[it.key()] = it->toString();
}

void Profiles::save()
{
    QJsonObject profiles, names;
    for (auto it = m_values.begin(); it != m_values.end(); ++it) {
        if (!it->isEmpty())
            profiles[it.key()] = QJsonObject::fromVariantMap(*it);
    }
    for (auto it = m_names.begin(); it != m_names.end(); ++it)
        names[it.key()] = it.value();
    QJsonObject root {{"enabled", m_enabled}, {"profiles", profiles}, {"programs", names}};
    if (!m_windows.isEmpty())
        root["windowsReference"] = m_windows;
    QString error;
    write(paths::config() + "/settings.json", QJsonDocument(root).toJson(), &error);
    setError(error);
}

// ---------------------------------------------------------------------------
// Files for games and driver

Environment Profiles::environment(const QString &profile, bool sessionOnly) const
{
    Environment env;
    const auto get = [&](const char *key) {
        const QVariantMap &setting = m_settings[key];
        const bool use = setting["available"].toBool() && (!sessionOnly || setting["session"].toBool());
        return (use ? value(profile, key) : setting["default"]).toString();
    };
    const auto flag = [&](const char *key, const char *name) {
        const QString v = get(key);
        if (v == "on" || v == "off")
            env[name] = v == "on" ? "1" : "0";
    };

    // DXVK and VKD3D-Proton have a queue in front of Vulkan, where the layer can't reach it
    if (get("lowLatency") != "off") {
        env["DXVK_CONFIG"] = "dxgi.maxFrameLatency=1;d3d9.maxFrameLatency=1";
        env["VKD3D_SWAPCHAIN_LATENCY_FRAMES"] = "2"; // counts the shown one, 1 costs a lot of frame rate
    }
    const QString vsync = get("vsync");
    if (vsync != "app")
        env["__GL_SYNC_TO_VBLANK"] = vsync == "off" || vsync == "fast" ? "0" : "1";
    if (const int x = get("anisotropy").toInt(); x >= 1)
        env["__GL_LOG_MAX_ANISO"] = QString::number(std::lround(std::log2(x)));
    if (get("gsync") == "off")
        env["__GL_VRR_ALLOWED"] = "0";
    if (const int amount = get("sharpening").toInt(); amount > 0) {
        env["__GL_SHARPEN_ENABLE"] = "1";
        env["__GL_SHARPEN_VALUE"] = QString::number(amount);
    }
    flag("fxaa", "__GL_ALLOW_FXAA_USAGE");
    flag("threaded", "__GL_THREADED_OPTIMIZATIONS");
    if (const QString mode = get("glYield"); mode != "app")
        env["__GL_YIELD"] = yieldMode(mode);
    if (get("indicator") == "on")
        env["__GL_SHOW_GRAPHICS_OSD"] = "1";
    if (get("shaderCache") == "off") {
        env["__GL_SHADER_DISK_CACHE"] = "0";
    } else if (const qint64 gb = get("shaderCache").toLongLong(); gb > 0) {
        env["__GL_SHADER_DISK_CACHE"] = "1";
        env["__GL_SHADER_DISK_CACHE_SIZE"] = QString::number(gb * 1000 * 1000 * 1000);
    }

    if (const QString preset = get("dlssPreset"); preset != "app") {
        env["DXVK_NVAPI_DRS_NGX_DLSS_SR_OVERRIDE"] = "on";
        env["DXVK_NVAPI_DRS_NGX_DLSS_SR_OVERRIDE_RENDER_PRESET_SELECTION"] =
            "render_preset_" + preset;
    }
    if (get("dlssUpgrade") == "on")
        env["PROTON_DLSS_UPGRADE"] = "1";
    if (const QString show = get("dlssIndicator"); show != "app") {
        env["DXVK_NVAPI_SET_NGX_DEBUG_OPTIONS"] = show == "on"
                                                       ? "DLSSIndicator=1024,DLSSGIndicator=2"
                                                       : "DLSSIndicator=0,DLSSGIndicator=0";
    }
    if (get("smoothMotion") == "on")
        env["NVPRESENT_ENABLE_SMOOTH_MOTION"] = "1";

    if (get("cudaFallback") == "on")
        env["LD_AUDIT"] = cudaLibrary();
    if (const QString uuid = get("gpuAssignment"); uuid != "auto") {
        for (const Computer::Card &card : m_computer.cards) {
            if (card.uuid != uuid)
                continue;
            env["VK_LOADER_DEVICE_SELECT"] = card.pciId; // the loader lists it first
            env["DXVK_FILTER_DEVICE_NAME"] = card.name;
            env["VKD3D_FILTER_DEVICE_NAME"] = card.name;
            env["CUDA_VISIBLE_DEVICES"] = uuid;
        }
    }
    // These are for nvapp-run, which knows the size of the display
    QString scaling = get("imageScaling");
    if (isOwn(profile, "dsr") && !isOwn(profile, "imageScaling") && get("dsr") != "off")
        scaling = "off"; // the game's own setting counts more than the one for all
    if (const double scale = renderScale(get("dsr"), scaling); scale != 1) {
        env["NVAPP_RENDER_SCALE"] = QString::number(scale, 'f', 4);
        if (!m_mainDisplay.isEmpty())
            env["NVAPP_DISPLAY"] = m_mainDisplay;
        if (const int fps = get("backgroundFps").toInt(); fps > 0)
            env["NVAPP_BACKGROUND_FPS"] = QString::number(fps);
    }
    return env;
}

QByteArray Profiles::layerConfig() const
{
    // Keep existing global sections stable when adding opt-in controls for one game.
    struct Field { const char *key, *name; bool writeDefault = false; };
    static constexpr Field keys[] = {
        {"lowLatency", "low_latency", true}, {"fpsLimit", "fps_limit", true},
        {"vsync", "vsync", true}, {"anisotropy", "anisotropy", true}, {"power", "power"},
        {"sampleOptimization", "sample_optimization"}, {"lodBias", "lod_bias"},
        {"negativeLod", "negative_lod"},
        {"textureQuality", "texture_quality"}, {"trilinear", "trilinear_optimization"},
        {"transparencyAA", "transparency_aa"}, {"backgroundFps", "background_fps"}};
    QByteArray out = "# Written by nvapp\n";
    const auto section = [&](const QString &name, const QString &profile) {
        out += "\n[" + name.toUtf8() + "]\n";
        for (const auto &[key, field, writeDefault] : keys) {
            if (isOwn(profile, key) || (profile == kGlobal && writeDefault))
                out += QByteArray(field) + "=" + value(profile, key).toString().toUtf8() + "\n";
        }
    };
    section(kGlobal, kGlobal);
    const QMap<QString, QString> programs = targets();
    for (auto it = programs.begin(); it != programs.end(); ++it)
        section(it.key(), it.value());
    return out;
}

// Rules for native OpenGL programs. The first rule that sets a key wins.
QByteArray Profiles::driverProfiles() const
{
    const auto settings = [&](const QString &profile) {
        QJsonArray list;
        const auto add = [&](const char *key, const QJsonValue &v) {
            list << QJsonObject {{"k", key}, {"v", v}};
        };
        const bool own = profile != kGlobal;
        // A program that goes back to the default has to undo the rule for all
        const auto relevant = [&](const char *key) {
            return own ? isOwn(profile, key) : value(profile, key) != defaultValue(key);
        };
        if (relevant("vsync")) {
            const QString v = value(profile, "vsync").toString();
            add("GLSyncToVblank", v != "off" && v != "fast");
        }
        if (relevant("anisotropy")) {
            const int x = value(profile, "anisotropy").toInt();
            // Cancel a global automatic override when a game uses its own filtering.
            if (x >= 1 || value(kGlobal, "anisotropy").toInt() > 0)
                add("GLLogMaxAniso", x > 1 ? int(std::lround(std::log2(x))) : 0);
        }
        if (relevant("gsync"))
            add("GLVRRAllowed", value(profile, "gsync").toString() != "off");
        if (relevant("sharpening")) {
            const int amount = value(profile, "sharpening").toInt();
            add("GLSharpenEnable", amount > 0);
            add("GLSharpenValue", amount);
        }
        if (relevant("fxaa"))
            add("GLAllowFXAAUsage", value(profile, "fxaa").toString() != "off");
        if (relevant("threaded"))
            add("GLThreadedOptimizations", value(profile, "threaded").toString() == "on");
        if (relevant("glYield"))
            add("GLYield", yieldMode(value(profile, "glYield").toString()));
        if (relevant("indicator"))
            add("GLShowGraphicsOSD", value(profile, "indicator").toString() == "on");
        return list;
    };

    QJsonArray rules;
    const auto rule = [&](const QJsonArray &pattern, const QJsonArray &list, const QString &name) {
        if (!list.isEmpty())
            rules << QJsonObject {{"pattern", pattern},
                                  {"profile", QJsonObject {{"name", "nvapp-" + name},
                                                           {"settings", list}}}};
    };
    const QMap<QString, QString> programs = targets();
    for (auto it = programs.begin(); it != programs.end(); ++it) {
        if (!it.key().startsWith("exe:"))
            continue;
        const QString exe = it.key().mid(4);
        for (const char *feature : {"procname", "cmdline"}) {
            rule({QJsonObject {{"feature", feature}, {"matches", exe}}}, settings(it.value()),
                 exe + "-" + feature);
        }
    }
    rule({}, settings(kGlobal), "all");
    return QJsonDocument(QJsonObject {{"rules", rules}}).toJson();
}

void Profiles::writeFiles()
{
    QString error;
    write(paths::config() + "/layer.conf", layerConfig(), &error);
    write(driverProfileFile(), driverProfiles(), &error);

    const auto lines = [](const Environment &env) {
        QByteArray out;
        for (auto it = env.begin(); it != env.end(); ++it)
            out += (it.key() + "=" + it.value() + "\n").toUtf8();
        return out;
    };
    // The whole desktop gets these, so only what nothing but games reads
    const Environment session = environment(kGlobal, true);
    if (session.isEmpty())
        QFile::remove(sessionFile());
    else
        write(sessionFile(), "# Written by nvapp\n" + lines(session), &error);

    QDir(paths::config() + "/env").removeRecursively();
    write(environmentFile(kGlobal), lines(environment(kGlobal)), &error);
    const QMap<QString, QString> programs = targets();
    for (auto it = programs.begin(); it != programs.end(); ++it) {
        const Environment own = environment(it.value());
        QByteArray out = lines(own);
        // Variables of the session that this game should not get
        for (auto g = session.begin(); g != session.end(); ++g) {
            if (!own.contains(g.key()))
                out += "-" + g.key().toUtf8() + "\n";
        }
        write(environmentFile(it.key()), out, &error);
    }
    setError(error);
}

void Profiles::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    if (enabled) {
        if (!installLayer())
            return;
        m_enabled = true;
        writeFiles();
    } else {
        m_enabled = false;
        removeLayer();
        QFile::remove(driverProfileFile());
        QFile::remove(sessionFile());
        QFile::remove(paths::config() + "/layer.conf");
        QDir(paths::config() + "/env").removeRecursively();
        setError({});
    }
    save();
    emit enabledChanged();
}

// Copied to the home directory: Steam's container brings the layers from there
// into the games, and an update of the app can't pull it away under a game.
bool Profiles::installLayer()
{
    const QString target = layerDirectory();
    QDir().mkpath(target);
    QString error;
    const auto copy = [&](const QString &name, const QString &to) {
        QFile source(paths::library(name));
        if (!source.open(QIODevice::ReadOnly))
            return false;
        const QByteArray data = source.readAll();
        QFile existing(to);
        if (existing.open(QIODevice::ReadOnly) && existing.readAll() == data)
            return true;
        if (!write(to, data, &error))
            return false;
        return QFile::setPermissions(to, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    };

    const struct { const char *arch, *bits, *file; } variants[] = {
        {"x86_64", "64", "libVkLayer_nvapp.so"},
        {"i686", "32", "libVkLayer_nvapp32.so"},
    };
    bool installed = false;
    for (const auto &[arch, bits, file] : variants) {
        if (!copy(file, target + "/" + file))
            continue; // the 32-bit variant is optional
        const QJsonObject layer {
            {"name", "VK_LAYER_NVAPP_game_settings"},
            {"type", "GLOBAL"},
            {"library_path", target + "/" + file},
            {"library_arch", bits},
            {"api_version", "1.4.0"},
            {"implementation_version", "1"},
            {"description", "Low latency, frame limits, V-Sync and filtering from nvapp"},
            {"disable_environment", QJsonObject {{"DISABLE_NVAPP", "1"}}},
        };
        const QJsonObject manifest {{"file_format_version", "1.2.1"}, {"layer", layer}};
        const bool written = write(manifestFile(arch), QJsonDocument(manifest).toJson(), &error);
        installed = installed || (written && qstrcmp(bits, "64") == 0);
    }
    copy("nvapp-run", paths::xdgData() + "/nvapp/nvapp-run");
    copy("libnvapp-cuda.so", cudaLibrary());
    if (!installed && error.isEmpty())
        error = "The Vulkan layer is missing from this installation.";
    setError(error);
    return installed;
}

void Profiles::removeLayer()
{
    QFile::remove(manifestFile("x86_64"));
    QFile::remove(manifestFile("i686"));
    // Running games still use the libraries, deleting them is safe: they stay
    // open until the last game ends.
    QDir(layerDirectory()).removeRecursively();
}
