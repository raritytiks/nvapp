#include "../layer/config.h"
#include "../layer/sampler.h"
#include "../layer/session.h"
#include "../layer/transparency.h"
#include "displays.h"
#include "driver.h"
#include "games.h"
#include "nvml.h"
#include "profiles.h"
#include "vibrance.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

class UnitTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_home;

    static Settings read(const Profiles &profiles, const std::string &app, const std::string &exe)
    {
        return parseSettings(profiles.layerConfig().toStdString(), {app, {exe}});
    }
    QByteArray file(const QString &path) const
    {
        QFile f(m_home.path() + "/" + path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

    // Paths start in the home folder, $HOME in the text stands for it
    void put(const QString &path, QByteArray data = {}) const
    {
        data.replace("$HOME", m_home.path().toUtf8());
        QFile f(m_home.path() + "/" + path);
        QDir().mkpath(QFileInfo(f).path());
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(data), data.size());
    }
    static QVariantMap game(const Games &games, const QString &id)
    {
        for (const QVariant &game : games.library()) {
            if (game.toMap()["id"] == id)
                return game.toMap();
        }
        return {};
    }

private slots:
    void initTestCase()
    {
        // Nothing of this may reach the real home directory
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", (m_home.path() + "/.config").toUtf8());
        qputenv("XDG_DATA_HOME", (m_home.path() + "/.local/share").toUtf8());
        qputenv("XDG_CACHE_HOME", (m_home.path() + "/.cache").toUtf8());
        QCOMPARE(QDir::homePath(), m_home.path());
    }
    void init()
    {
        for (const char *folder : {"/.config", "/.local/share/faugus-launcher", "/.wine", "/Games"})
            QDir(m_home.path() + folder).removeRecursively();
    }

    // What is set in the app arrives in the layer
    void layerFollowsProfiles()
    {
        Profiles p({7});
        p.set("global", "lowLatency", "ultra");
        p.set("global", "fpsLimit", 160);
        p.set("steam:1000", "fpsLimit", 0);
        p.set("steam:1000", "vsync", "fast");
        p.set("exe:Game.exe", "lowLatency", "off");
        p.set("exe:Game.exe", "anisotropy", 16);

        const Settings other = read(p, "10", "other.exe");
        QVERIFY(other.active);
        QCOMPARE(other.lowLatency, LowLatency::Ultra);
        QCOMPARE(other.fpsLimit, 160);
        QCOMPARE(other.vsync, VSync::App);

        const Settings steam = read(p, "1000", "some.exe");
        QCOMPARE(steam.lowLatency, LowLatency::Ultra); // from all games
        QCOMPARE(steam.fpsLimit, 0);                   // own, although it is the default
        QCOMPARE(steam.vsync, VSync::Fast);

        const Settings exe = read(p, "", "game.exe");
        QCOMPARE(exe.lowLatency, LowLatency::Off);
        QCOMPARE(exe.anisotropy, 16);
    }

    void explicitGameSettings()
    {
        Profiles p({7});
        p.set("global", "lowLatency", "boost");
        const QString game = "steam:1234";
        p.set(game, "lowLatency", "ultra");
        p.set(game, "power", "max");
        p.set(game, "fpsLimit", 0);
        p.set(game, "vsync", "app");
        p.set(game, "trilinear", "off");
        p.set(game, "textureQuality", "highPerformance");
        p.set(game, "gsync", "off");
        p.set(game, "gdi", "on"); // only exists on Windows
        QCOMPARE(p.ownCount(game), 7);
        QVERIFY(p.isOwn(game, "fpsLimit"));
        QVERIFY(p.isOwn(game, "vsync"));
        QVERIFY(!p.isOwn(game, "gdi"));
        p.set("global", "fpsLimit", 120);
        p.set("global", "vsync", "on");
        p.set("global", "trilinear", "on");
        const auto own = read(p, "1234", "game.exe");
        QCOMPARE(own.lowLatency, LowLatency::Ultra);
        QVERIFY(own.wantsBoost());
        QCOMPARE(own.fpsLimit, 0);
        QCOMPARE(own.vsync, VSync::App);
        QCOMPARE(own.anisotropyCap, 2);
        QVERIFY(!own.trilinearOptimization);
        QCOMPARE(p.environment(game)["__GL_VRR_ALLOWED"], "0");
        QVERIFY(!p.environment(game).contains("__GL_SYNC_TO_VBLANK"));
        const auto other = read(p, "2", "other.exe");
        QCOMPARE(other.lowLatency, LowLatency::Boost);
        QCOMPARE(other.fpsLimit, 120);
        QCOMPARE(other.anisotropyCap, 0);
        QVERIFY(!other.preferPerformance);
        QVERIFY(other.trilinearOptimization);
        p.reset(game, "fpsLimit");
        QCOMPARE(read(p, "1234", "game").fpsLimit, 120);
        p.set(game, "fxaa", "off");
        QCOMPARE(p.environment(game)["__GL_ALLOW_FXAA_USAGE"], "0");
        QVERIFY(!p.environment("global").contains("__GL_ALLOW_FXAA_USAGE"));
        p.set(game, "lowLatency", "off");
        QVERIFY(read(p, "1234", "game").wantsBoost());
        p.set(game, "power", "normal");
        QVERIFY(!read(p, "1234", "game").wantsBoost());
    }

    void textureFiltering()
    {
        VkSamplerCreateInfo base {};
        base.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        base.minFilter = base.magFilter = VK_FILTER_LINEAR;
        base.maxLod = 9;
        base.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        base.mipLodBias = -1;
        base.anisotropyEnable = VK_TRUE;
        base.maxAnisotropy = 16;
        Profiles p({7});
        p.set("steam:7", "textureQuality", "highPerformance");
        auto cfg = read(p, "7", "test");
        auto adjusted = textureSampler(base, cfg, true, 16);
        QCOMPARE(adjusted.maxAnisotropy, 2.0f);
        QCOMPARE(adjusted.mipmapMode, VK_SAMPLER_MIPMAP_MODE_LINEAR);
        QCOMPARE(adjusted.mipLodBias, -1.0f);
        p.set("steam:7", "negativeLod", "clamp");
        p.set("steam:7", "sampleOptimization", "on");
        p.set("steam:7", "trilinear", "on");
        p.reset("steam:7", "textureQuality");
        cfg = read(p, "7", "test");
        adjusted = textureSampler(base, cfg, true, 16);
        QCOMPARE(adjusted.maxAnisotropy, 4.0f);
        QCOMPARE(adjusted.mipmapMode, VK_SAMPLER_MIPMAP_MODE_NEAREST);
        QCOMPARE(adjusted.mipLodBias, 0.0f);
        cfg.anisotropy = 16;
        QCOMPARE(textureSampler(base, cfg, true, 8).maxAnisotropy, 8.0f);
        base.compareEnable = VK_TRUE;
        QCOMPARE(textureSampler(base, cfg, true, 8).maxAnisotropy, 16.0f);
        base.compareEnable = VK_FALSE;
        base.anisotropyEnable = VK_FALSE;
        QVERIFY(!textureSampler(base, cfg, false, 8).anisotropyEnable);
        cfg.active = false;
        QCOMPARE(textureSampler(base, cfg, true, 8).mipLodBias, -1.0f);
    }

    void anisotropyOff()
    {
        Profiles p({7});
        const QString game = "exe:Game";
        p.set("global", "anisotropy", 16);
        p.set(game, "anisotropy", 1); // Off, distinct from application-controlled
        VkSamplerCreateInfo base {};
        base.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        base.minFilter = base.magFilter = VK_FILTER_LINEAR;
        base.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        base.maxLod = 9;
        base.anisotropyEnable = VK_TRUE;
        base.maxAnisotropy = 8;
        const auto apply = [&] { return textureSampler(base, read(p, "", "game"), true, 16); };
        QVERIFY(!apply().anisotropyEnable);
        QCOMPARE(p.environment(game)["__GL_LOG_MAX_ANISO"], "0");
        const auto rules = QJsonDocument::fromJson(p.driverProfiles())["rules"].toArray();
        QCOMPARE(rules[0]["profile"]["settings"][0]["k"].toString(), "GLLogMaxAniso");
        QCOMPARE(rules[0]["profile"]["settings"][0]["v"].toInt(-1), 0);
        QCOMPARE(p.environment("global")["__GL_LOG_MAX_ANISO"], "4");
        base.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        QVERIFY(!apply().anisotropyEnable);
        base.compareEnable = VK_TRUE;
        QVERIFY(apply().anisotropyEnable);
        base.compareEnable = VK_FALSE;
        base.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        p.set(game, "anisotropy", 0);
        QVERIFY(apply().anisotropyEnable);
        QCOMPARE(apply().maxAnisotropy, 8.0f);
        QVERIFY(!p.environment(game).contains("__GL_LOG_MAX_ANISO"));
        p.reset(game, "anisotropy");
        QCOMPARE(apply().maxAnisotropy, 16.0f);
        p.set("global", "anisotropy", 1);
        QVERIFY(!apply().anisotropyEnable);
        QTest::qWait(250);
        Profiles restored({7});
        QCOMPARE(read(restored, "", "game").anisotropy, 1);
    }

    void filterOverrides()
    {
        Profiles p({7});
        VkSamplerCreateInfo base {};
        base.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        base.minFilter = base.magFilter = VK_FILTER_LINEAR;
        base.maxLod = 6;
        base.mipLodBias = 0.75f;
        base.anisotropyEnable = VK_TRUE;
        base.maxAnisotropy = 16;
        const auto apply = [&] { return textureSampler(base, read(p, "9", "game"), true, 16); };
        p.set("global", "sampleOptimization", "8x");
        p.set("global", "textureQuality", "highQuality");
        p.set("global", "lodBias", "-0.5");
        QCOMPARE(apply().mipmapMode, VK_SAMPLER_MIPMAP_MODE_LINEAR);
        QCOMPARE(apply().maxAnisotropy, 8.0f);
        QCOMPARE(apply().mipLodBias, -0.5f);
        QCOMPARE(textureSampler(base, read(p, "9", "game"), true, 16, 0.25f).mipLodBias, -0.25f);
        p.set("steam:9", "negativeLod", "clamp");
        p.set("steam:9", "sampleOptimization", "2x");
        QCOMPARE(apply().mipLodBias, 0.0f);
        QCOMPARE(apply().maxAnisotropy, 2.0f);
        p.set("steam:9", "lodBias", "app");
        p.set("steam:9", "anisotropy", 8);
        p.set("steam:9", "trilinear", "on");
        QCOMPARE(apply().mipLodBias, 0.75f);
        QCOMPARE(apply().maxAnisotropy, 8.0f);
        QCOMPARE(apply().mipmapMode, VK_SAMPLER_MIPMAP_MODE_NEAREST);
        base.minFilter = VK_FILTER_NEAREST;
        QCOMPARE(apply().maxAnisotropy, 16.0f);
        base.minFilter = VK_FILTER_LINEAR;
        p.set("steam:9", "lodBias", "0");
        QCOMPARE(apply().mipLodBias, 0.0f);
        p.set("steam:9", "lodBias", "nan");
        QCOMPARE(apply().mipLodBias, 0.75f);
        base.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        p.set("steam:9", "textureQuality", "performance");
        p.reset("steam:9", "anisotropy");
        QCOMPARE(apply().maxAnisotropy, 2.0f);
        p.reset("steam:9", "sampleOptimization");
        QCOMPARE(apply().maxAnisotropy, 4.0f);
    }

    void backgroundLimit()
    {
        Profiles p({7});
        QCOMPARE(read(p, "3", "game").backgroundFps, 0);
        p.set("global", "backgroundFps", 30);
        p.set("steam:3", "backgroundFps", 0);
        QCOMPARE(read(p, "4", "game").backgroundFps, 30);
        QCOMPARE(read(p, "3", "game").backgroundFps, 0);
        QCOMPARE(read(p, "4", "game").fpsLimit, 0);
        QCOMPARE(parseSettings("[global]\nbackground_fps=2\n", {}).backgroundFps, 0);
    }

    void transparencyAntialiasing()
    {
        Profiles p({7});
        p.set("steam:3", "transparencyAA", 4);
        QCOMPARE(read(p, "3", "game").transparencyAA, 4);
        QCOMPARE(read(p, "4", "game").transparencyAA, 0);

        const uint32_t kill[] = {0x07230203, 0, 0, 0, 0, (2u << 16) | 17, 252, (1u << 16) | 252};
        QVERIFY(discardsPixels(kill, sizeof(kill)));
        QVERIFY(!discardsPixels(kill, sizeof(kill) - 4)); // 252 is an operand there
        const uint32_t broken[] = {0x07230203, 0, 0, 0, 0, 17, (1u << 16) | 252};
        QVERIFY(!discardsPixels(broken, sizeof(broken))); // must end
        QVERIFY(!discardsPixels(kill + 1, sizeof(kill) - 4));
        QVERIFY(!discardsPixels(nullptr, 0));

        VkPipelineMultisampleStateCreateInfo samples {};
        samples.rasterizationSamples = VK_SAMPLE_COUNT_8_BIT;
        QCOMPARE(supersampled(samples, 4).minSampleShading, 0.5f);
        QVERIFY(supersampled(samples, 4).sampleShadingEnable);
        samples.rasterizationSamples = VK_SAMPLE_COUNT_2_BIT;
        QCOMPARE(supersampled(samples, 8).minSampleShading, 1.0f);
        samples.sampleShadingEnable = VK_TRUE;
        samples.minSampleShading = 1;
        QCOMPARE(supersampled(samples, 1).minSampleShading, 1.0f); // never less than the game wants

        VkPipelineRasterizationStateCreateInfo raster {};
        VkGraphicsPipelineCreateInfo info {};
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        QVERIFY(usesMultisampling(info));
        info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR;
        QVERIFY(!usesMultisampling(info));
        info.flags = 0;
        raster.rasterizerDiscardEnable = VK_TRUE;
        info.pMultisampleState = reinterpret_cast<VkPipelineMultisampleStateCreateInfo *>(1); // allowed then
        QVERIFY(!usesMultisampling(info));
        raster.rasterizerDiscardEnable = VK_FALSE;
        info.pMultisampleState = &samples;
        const VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_RASTERIZATION_SAMPLES_EXT};
        VkPipelineDynamicStateCreateInfo state {};
        state.dynamicStateCount = 1;
        state.pDynamicStates = dynamic;
        info.pDynamicState = &state;
        QVERIFY(usesMultisampling(info));
        state.dynamicStateCount = 2;
        QVERIFY(!usesMultisampling(info));
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        info.pDynamicState = nullptr;
        QVERIFY(!usesMultisampling(info));
    }

    void renderScale()
    {
        Computer computer {7, {}, true};
        Profiles p(computer), without({7});
        const auto scale = [&](const char *profile) { return p.environment(profile).value("NVAPP_RENDER_SCALE"); };
        without.set("global", "dsr", "4.00");
        QVERIFY(without.environment("global").isEmpty()); // gamescope is missing
        QCOMPARE(scale("global"), QString());
        p.set("global", "dsr", "4.00");
        QCOMPARE(scale("global"), "2.0000");
        p.set("global", "dsr", "2.25");
        QCOMPARE(scale("global"), "1.5000");
        p.set("global", "dsr", "1.78");
        QCOMPARE(scale("global"), "1.3333");
        p.set("steam:1", "imageScaling", "67");
        QCOMPARE(scale("steam:1"), "0.6667");
        p.set("steam:1", "imageScaling", "off");
        QCOMPARE(scale("steam:1"), "1.3333"); // the one for all
        p.set("global", "dsr", "off");
        p.set("global", "imageScaling", "50");
        QCOMPARE(scale("global"), "0.5000");
        p.set("steam:2", "dsr", "4.00");
        QCOMPARE(scale("steam:2"), "2.0000"); // its own beats the one for all
        p.setMainDisplay("DP-1");
        p.set("global", "backgroundFps", 20);
        QCOMPARE(p.environment("global")["NVAPP_DISPLAY"], "DP-1");
        QCOMPARE(p.environment("global")["NVAPP_BACKGROUND_FPS"], "20");
        QVERIFY(!p.environment("global", true).contains("NVAPP_RENDER_SCALE")); // not for the desktop
    }

    void cudaAndCards()
    {
        Computer computer {7, {{"Card A", "GPU-a", "10de:0001"}}};
        Profiles one(computer);
        one.set("global", "gpuAssignment", "GPU-a");
        QVERIFY(one.environment("global").isEmpty()); // nothing to choose
        computer.cards << Computer::Card {"Card B", "GPU-b", "10de:0002"};
        Profiles two(computer);
        two.set("exe:train", "gpuAssignment", "GPU-b");
        const Environment env = two.environment("exe:train");
        QCOMPARE(env["VK_LOADER_DEVICE_SELECT"], "10de:0002");
        QCOMPARE(env["DXVK_FILTER_DEVICE_NAME"], "Card B");
        QCOMPARE(env["CUDA_VISIBLE_DEVICES"], "GPU-b");
        QVERIFY(!env.contains("LD_AUDIT"));
        two.set("exe:train", "cudaFallback", "on");
        QVERIFY(two.environment("exe:train")["LD_AUDIT"].endsWith("/nvapp/libnvapp-cuda.so"));
        QVERIFY(two.environment("global").isEmpty());
        QCOMPARE(two.launchSettings("exe:train").size(), 2);
    }

    void vibranceVersions()
    {
        for (const char *version : {"575.51.03", "580.178.04", "595.80", "610.43.03", "615.71.10", "620.85.02", "621.73.07"})
            QVERIFY(vibrance::known(version));
        for (const char *version : {"", "nonsense", "570.144", "600.10", "616.1", "622.1", "700.1"})
            QVERIFY(!vibrance::known(version)); // never guess
        QVERIFY(!vibrance::get("no such display"));
        QVERIFY(!vibrance::get("../../x"));
    }

    void openGlOptions()
    {
        Profiles p({7});
        p.set("global", "shaderCache", "off");
        QCOMPARE(p.environment("global", true)["__GL_SHADER_DISK_CACHE"], "0");
        QVERIFY(!p.environment("global").contains("__GL_SHADER_DISK_CACHE_SIZE"));
        p.set("global", "shaderCache", "5");
        QCOMPARE(p.environment("global", true)["__GL_SHADER_DISK_CACHE_SIZE"], "5000000000");
        QCOMPARE(p.environment("global", true)["__GL_SHADER_DISK_CACHE"], "1");
        p.set("global", "fxaa", "off");
        p.set("exe:Game", "fxaa", "on");
        p.set("exe:Game", "glYield", "usleep");
        const auto env = p.environment("exe:Game");
        QCOMPARE(env["__GL_ALLOW_FXAA_USAGE"], "1");
        QCOMPARE(env["__GL_YIELD"], "USLEEP");
        QVERIFY(!p.environment("global").contains("__GL_YIELD"));
        QVERIFY(p.driverProfiles().contains("GLYield"));
        p.set("exe:Game", "glYield", "nothing");
        QCOMPARE(p.environment("exe:Game")["__GL_YIELD"], "NOTHING");
        p.reset("exe:Game", "glYield");
        QVERIFY(!p.environment("exe:Game").contains("__GL_YIELD"));
    }

    void layerLeavesDesktopAlone()
    {
        Profiles p({7});
        p.set("global", "fpsLimit", 60);
        QVERIFY(!read(p, "", "kwin_wayland").active);
        QVERIFY(!read(p, "", "plasmashell").active);
        p.set("exe:mpv", "vsync", "on");
        QVERIFY(read(p, "", "mpv").active);
    }

    void layerIgnoresBrokenFiles()
    {
        const ProcessId id {"1", {"game"}};
        QVERIFY(parseSettings("", id).active);
        const Settings s = parseSettings("fps_limit=60\n[global\n[global]\nfps_limit=-5\n=\nvsync=???\n"
                                         "low_latency\nanisotropy=99999999999999999999\n", id);
        QCOMPARE(s.fpsLimit, 0);
        QCOMPARE(s.vsync, VSync::App);
        QCOMPARE(s.anisotropy, 16);
        QCOMPARE(parseSettings("[global]\nfps_limit=3\n", id).fpsLimit, 0); // would freeze a game
    }

    void profilesFallBack()
    {
        Profiles p({7});
        QCOMPARE(p.value("steam:1", "lowLatency").toString(), "off");
        p.set("global", "lowLatency", "on");
        QCOMPARE(p.value("steam:1", "lowLatency").toString(), "on");
        QVERIFY(!p.isOwn("steam:1", "lowLatency"));
        p.set("steam:1", "lowLatency", "off");
        QVERIFY(p.isOwn("steam:1", "lowLatency"));
        QCOMPARE(p.value("steam:1", "lowLatency").toString(), "off");
        p.reset("steam:1", "lowLatency");
        QCOMPARE(p.value("steam:1", "lowLatency").toString(), "on");
        p.set("global", "lowLatency", "off");
        QCOMPARE(p.ownCount("global"), 0); // the default needs no entry
        p.set("global", "unknown", 1);
        QCOMPARE(p.ownCount("global"), 0);
    }

    void environmentVariables()
    {
        Profiles p({7});
        QVERIFY(p.environment("global").isEmpty());
        p.set("global", "vsync", "off");
        p.set("global", "anisotropy", 16);
        p.set("steam:1", "sharpening", 40);
        p.set("steam:1", "dlssPreset", "latest");
        p.set("steam:1", "vsync", "app");
        const Environment game = p.environment("steam:1");
        QCOMPARE(p.environment("global")["__GL_SYNC_TO_VBLANK"], "0");
        QCOMPARE(p.environment("global")["__GL_LOG_MAX_ANISO"], "4");
        QVERIFY(!game.contains("__GL_SYNC_TO_VBLANK"));
        QCOMPARE(game["__GL_SHARPEN_ENABLE"], "1");
        QCOMPARE(game["__GL_SHARPEN_VALUE"], "40");
        QCOMPARE(game["DXVK_NVAPI_DRS_NGX_DLSS_SR_OVERRIDE"], "on");
        QCOMPARE(game["DXVK_NVAPI_DRS_NGX_DLSS_SR_OVERRIDE_RENDER_PRESET_SELECTION"], "render_preset_latest");
        // V-Sync does not need the launch command, sharpening does
        QCOMPARE(p.launchSettings("steam:1"), (QStringList {"DLSS model", "Image sharpening"}));
    }

    // The layer can't shorten the queue that DXVK and VKD3D-Proton have in front of it
    void lowLatencyInDirectX()
    {
        Profiles p({7});
        QVERIFY(!p.environment("global").contains("DXVK_CONFIG"));
        p.set("global", "lowLatency", "on");
        p.set("steam:1", "lowLatency", "off");
        p.set("steam:2", "lowLatency", "ultra");
        QCOMPARE(p.environment("global")["DXVK_CONFIG"], "dxgi.maxFrameLatency=1;d3d9.maxFrameLatency=1");
        QCOMPARE(p.environment("global", true)["VKD3D_SWAPCHAIN_LATENCY_FRAMES"], "2");
        QVERIFY(!p.environment("steam:1").contains("DXVK_CONFIG"));
        QVERIFY(p.environment("steam:2").contains("DXVK_CONFIG"));
        QCOMPARE(p.launchSettings("steam:1"), QStringList {"Low Latency Mode"});
        QVERIFY(p.launchSettings("global").isEmpty()); // the session has it
    }

    void runCommandKeepsDxvkOptions()
    {
        const QString run = QCoreApplication::applicationDirPath() + "/nvapp-run";
        const QString ours = "dxgi.maxFrameLatency=1;d3d9.maxFrameLatency=1";
        Profiles p({7});
        p.set("global", "lowLatency", "on");
        p.set("steam:5", "lowLatency", "off");
        p.writeFiles();
        const auto config = [&](const QString &app, const QString &present) {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("SteamAppId", app);
            env.insert("DXVK_CONFIG", present);
            process.setProcessEnvironment(env);
            process.start(run, {"sh", "-c", "echo \"${DXVK_CONFIG-unset}\""});
            process.waitForFinished();
            return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        };
        QCOMPARE(config("1", ""), ours);
        QCOMPARE(config("1", ours), ours);
        QCOMPARE(config("1", "dxvk.hud = fps"), ours + ";dxvk.hud = fps");
        QCOMPARE(config("1", ours + ";dxvk.hud = fps"), ours + ";dxvk.hud = fps");
        QCOMPARE(config("5", ours), "unset");
        QCOMPARE(config("5", ours + ";dxvk.hud = fps"), "dxvk.hud = fps");
    }

    void smoothMotionNeedsNewCard()
    {
        Profiles old({7}), ada({Nvml::kArchAda});
        for (Profiles *p : {&old, &ada})
            p->set("global", "smoothMotion", "on");
        QVERIFY(!old.environment("global").contains("NVPRESENT_ENABLE_SMOOTH_MOTION"));
        QCOMPARE(ada.environment("global")["NVPRESENT_ENABLE_SMOOTH_MOTION"], "1");
    }

    void driverProfiles()
    {
        Profiles p({7});
        p.set("global", "vsync", "off");
        p.set("exe:glxgears", "vsync", "app");
        const QJsonArray rules = QJsonDocument::fromJson(p.driverProfiles())["rules"].toArray();
        QCOMPARE(rules.size(), 3); // the program by two features, then all
        const auto first = [](const QJsonValue &rule) { return rule["profile"]["settings"][0]; };
        QCOMPARE(rules[0]["pattern"][0]["matches"].toString(), "glxgears");
        QCOMPARE(first(rules[0])["k"].toString(), "GLSyncToVblank");
        QCOMPARE(first(rules[0])["v"].toBool(), true); // undoes the rule for all
        QVERIFY(rules[2]["pattern"].toArray().isEmpty());
        QCOMPARE(first(rules[2])["v"].toBool(), false);
    }

    void turnOnAndOff()
    {
        const QString manifest = ".local/share/vulkan/implicit_layer.d/nvapp.x86_64.json";
        {
            Profiles p({7});
            p.set("global", "vsync", "off");
            p.set("global", "sharpening", 20);
            p.set("global", "dlssPreset", "k");
            p.set("steam:5", "dlssPreset", "app");
            QTest::qWait(300);
            QVERIFY(file(".config/nvapp/layer.conf").isEmpty()); // nothing while it is off
            p.setEnabled(true);
            QCOMPARE(p.error(), QString());
            const QJsonDocument json = QJsonDocument::fromJson(file(manifest));
            const QString library = json["layer"]["library_path"].toString();
            QVERIFY(library.startsWith(m_home.path()));
            QVERIFY(QFileInfo(library).size() > 10000);
            QVERIFY(file(".config/nvapp/layer.conf").contains("[steam:5]"));
            const QByteArray game = file(".config/nvapp/env/steam-5.env");
            QVERIFY(game.contains("-DXVK_NVAPI_DRS_NGX_DLSS_SR_OVERRIDE\n"));
            QVERIFY(game.contains("__GL_SHARPEN_VALUE=20\n"));
            // The desktop only gets what nothing but games reads
            const QByteArray session = file(".config/environment.d/60-nvapp.conf");
            QVERIFY(session.contains("DXVK_NVAPI_DRS_NGX_DLSS_SR_OVERRIDE=on"));
            QVERIFY(!session.contains("__GL_"));
            QCOMPARE(p.launchSettings("global"), QStringList {"Image sharpening"});
            QVERIFY(file(".nv/nvidia-application-profiles-rc.d/60-nvapp").contains("GLSyncToVblank"));
        }
        // An update of the app may need more variables for the same settings
        const QString variables = m_home.path() + "/.config/nvapp/env/global.env";
        QVERIFY(QFile::remove(variables));
        Profiles again({7});
        QVERIFY(again.enabled());
        QTRY_VERIFY(QFile::exists(variables));
        QCOMPARE(again.value("global", "vsync").toString(), "off");
        again.setEnabled(false);
        QVERIFY(file(manifest).isEmpty());
        QVERIFY(file(".config/nvapp/layer.conf").isEmpty());
        QVERIFY(file(".config/environment.d/60-nvapp.conf").isEmpty());
        QVERIFY(file(".nv/nvidia-application-profiles-rc.d/60-nvapp").isEmpty());
        QCOMPARE(again.value("global", "vsync").toString(), "off"); // choices are kept
    }

    void runCommandSetsVariables()
    {
        const QString run = QCoreApplication::applicationDirPath() + "/nvapp-run";
        Profiles p({7});
        p.set("global", "dlssUpgrade", "on");
        p.set("steam:5", "sharpening", 30);
        p.set("steam:5", "anisotropy", 1);
        p.set("steam:5", "glYield", "usleep");
        p.set("steam:5", "dlssUpgrade", "app");
        p.writeFiles();
        const auto environment = [&](const QString &app) {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("SteamAppId", app);
            env.insert("PROTON_DLSS_UPGRADE", "1"); // as the session has it
            process.setProcessEnvironment(env);
            process.start(run, {"env"});
            process.waitForFinished();
            return QString::fromUtf8(process.readAllStandardOutput()).split('\n');
        };
        const QStringList own = environment("5"), other = environment("6");
        QVERIFY(own.contains("__GL_LOG_MAX_ANISO=0"));
        QVERIFY(own.contains("__GL_YIELD=USLEEP"));
        QVERIFY(!other.contains("__GL_YIELD=USLEEP"));
        QVERIFY(own.contains("__GL_SHARPEN_VALUE=30"));
        QVERIFY(!own.contains("PROTON_DLSS_UPGRADE=1"));
        QVERIFY(other.contains("PROTON_DLSS_UPGRADE=1"));
        QVERIFY(!environment("../../x").contains("__GL_SHARPEN_VALUE=30"));
    }

    void runCommandScales()
    {
        const QString run = QCoreApplication::applicationDirPath() + "/nvapp-run";
        QTemporaryDir bin;
        const QString fake = bin.path() + "/gamescope";
        QFile script(fake);
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\necho \"preload=$LD_PRELOAD vsync=$__GL_SYNC_TO_VBLANK\"\n"
                     "while [ \"$1\" != -- ]; do printf '%s ' \"$1\"; shift; done; echo; shift; exec \"$@\"\n");
        script.close();
        script.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
        Computer computer {7, {}, true};
        Profiles p(computer);
        p.set("global", "imageScaling", "67");
        p.set("global", "vsync", "off");
        p.set("global", "backgroundFps", 25);
        p.set("steam:5", "imageScaling", "off");
        p.set("steam:5", "dsr", "2.25");
        p.set("steam:6", "imageScaling", "off");
        p.writeFiles();
        const auto start = [&](const QString &app, const QString &size, bool inside = false) {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("PATH", bin.path() + ":" + env.value("PATH"));
            env.insert("SteamAppId", app);
            env.insert("LD_PRELOAD", "libc.so.6"); // like the overlay of Steam
            env.insert("NVAPP_DISPLAY_SIZE", size);
            if (inside)
                env.insert("GAMESCOPE_WAYLAND_DISPLAY", "gamescope-0");
            process.setProcessEnvironment(env);
            process.start(run, {"sh", "-c", "echo game=$1 preload=$LD_PRELOAD vsync=$__GL_SYNC_TO_VBLANK "
                                            "scale=$NVAPP_RENDER_SCALE", "sh", "a b"});
            process.waitForFinished();
            return QString::fromUtf8(process.readAllStandardOutput()).trimmed().split('\n');
        };
        const QString game = "game=a b preload=libc.so.6 vsync=0 scale=";
        QStringList out = start("1", "2560x1440");
        QCOMPARE(out.size(), 3);
        QCOMPARE(out[0], "preload= vsync="); // the settings are not for gamescope
        QCOMPARE(out[1].trimmed(), "-f -W 2560 -H 1440 -w 1706 -h 960 -F nis --sharpness 10 -o 25");
        QCOMPARE(out[2], game);
        out = start("5", "2560x1440");
        QCOMPARE(out.value(1).trimmed(), "-f -W 2560 -H 1440 -w 3840 -h 2160 -F linear -o 25");
        QCOMPARE(out.value(2), game);
        QCOMPARE(start("6", "2560x1440"), QStringList {game});        // no scaling
        QCOMPARE(start("1", "2560x1440", true), QStringList {game});  // already inside
        QCOMPARE(start("1", "nonsense"), QStringList {game});         // still has to start
        QVERIFY(QFile::remove(fake));
        QCOMPARE(start("1", "2560x1440"), QStringList {game});
    }

    void vdf()
    {
        const QVariantMap map = parseVdf("\"AppState\" { // x\n \"appid\" \"5\"\n \"name\" \"A \\\"b\\\"\"\n"
                                         " \"Empty\" {}\n \"C\" { \"d\" \"e\" } }\n");
        const QVariantMap app = map["appstate"].toMap();
        QCOMPARE(app["appid"].toString(), "5");
        QCOMPARE(app["name"].toString(), "A \"b\"");
        QCOMPARE(app["c"].toMap()["d"].toString(), "e");
        for (const QByteArray broken : {"\"a", "{", "}", "\"a\" {", "\"a\" \"b\\", "\"a\" {\"b\"", ""})
            parseVdf(broken); // must end
        parseVdf(QByteArray(100000, '{'));
        QByteArray deep;
        for (int i = 0; i < 100000; ++i)
            deep += "\"a\" {";
        parseVdf(deep);
    }

    void heroicGames()
    {
        put(".config/heroic/store_cache/legendary_library.json",
            R"({"library":[{"app_name":"a1","title":"Epic Game","art_square":"address"}]})");
        put(".config/heroic/legendaryConfig/legendary/installed.json",
            R"({"a1":{"title":"old","executable":"Start.exe","install_path":"$HOME/Games/Epic","is_dlc":false},
                "a2":{"title":"Addition","executable":"Add.exe","install_path":"","is_dlc":true}})");
        put(".config/heroic/store/timestamp.json", R"({"a1":{"lastPlayed":"2026-01-02T03:04:05.678Z"}})");
        put(".config/heroic/GamesConfig/a1.json", R"({"a1":{"wrapperOptions":[{"exe":"/usr/bin/nvapp-run","args":""}]}})");
        // The hash of the address with the size that Heroic asks for
        const QString cover = ".config/heroic/images-cache/"
            + QCryptographicHash::hash("address?h=400&resize=1&w=300", QCryptographicHash::Sha256).toHex();
        put(cover);
        put("Games/Epic/Project/Binaries/Win64/Project-Win64-Shipping.exe");
        put("Games/Epic/Engine/Binaries/Win64/Tool-Win64-Shipping.exe");

        put(".config/heroic/store_cache/gog_library.json", R"({"games":[{"app_name":"7","title":"GOG Game"},
            {"app_name":"8","title":"Removed","is_installed":true,"install":{"executable":"Removed.exe"}}]})");
        put(".config/heroic/gog_store/installed.json",
            R"({"installed":[{"appName":"7","executable":"","install_path":"$HOME/Games/Gog"}]})");
        put("Games/Gog/goggame-7.info", R"({"playTasks":[{"path":"Setup.exe"},{"isPrimary":true,"path":"bin\\Gog.exe"}]})");
        put(".config/heroic/store_cache/nile_library.json", R"({"library":[{"app_name":"n","title":"Amazon Game"}]})");
        put(".config/heroic/nile_config/nile/installed.json", R"([{"id":"n","path":"$HOME/Games/Nile"}])");
        put("Games/Nile/fuel.json", R"({"Main":{"Command":"Nile.exe"}})");
        put(".config/heroic/sideload_apps/library.json", R"({"games":[
            {"app_name":"s","title":"Own Game","is_installed":true,"install":{"executable":"/opt/own/game"}},
            {"app_name":"t","title":"Bad","is_installed":true,"install":{"executable":"a\n[global]\nfps_limit=10"}}]})");

        const Games games;
        QCOMPARE(games.library().size(), 4);
        const QVariantMap epic = game(games, "exe:Start.exe");
        QCOMPARE(epic["name"].toString(), "Epic Game");
        QCOMPARE(epic["launcher"].toString(), "Heroic");
        QCOMPARE(epic["played"].toLongLong(), 1767323045);
        QCOMPARE(epic["cover"].toString(), QUrl::fromLocalFile(m_home.path() + "/" + cover).toString());
        QCOMPARE(games.library().first().toMap(), epic); // the last one that was played
        QVERIFY(games.usesRunCommand("exe:Start.exe"));
        QVERIFY(!games.usesRunCommand("exe:Gog.exe"));
        QCOMPARE(games.otherPrograms(), (QMap<QString, QStringList> {{"exe:Start.exe", {"Project-Win64-Shipping.exe"}}}));
        QCOMPARE(game(games, "exe:Gog.exe")["name"].toString(), "GOG Game");
        QCOMPARE(game(games, "exe:Nile.exe")["name"].toString(), "Amazon Game");
        QCOMPARE(game(games, "exe:game")["name"].toString(), "Own Game");
    }

    void faugusGames()
    {
        put(".local/share/faugus-launcher/covers/one.png");
        put(".local/share/faugus-launcher/games.json", R"([
            {"title":"One","path":"/data/One/One.exe","cover":"$HOME/.local/share/faugus-launcher/covers/one.png",
             "launch_arguments":"A=1 nvapp-run","last_played":"2026-01-02T03:04:05.123456"},
            {"title":"Two","path":"","epic_app":"e","last_played":"","cover":""},
            {"title":"Broken","path":""}])");
        put(".config/faugus-launcher/legendary/installed.json", R"({"e":{"executable":"Bin/Two.exe","install_path":"/data/Two"}})");
        const Games games;
        QCOMPARE(games.library().size(), 2);
        const QVariantMap one = game(games, "exe:One.exe");
        QCOMPARE(one["name"].toString(), "One");
        QCOMPARE(one["launcher"].toString(), "Faugus Launcher");
        QVERIFY(one["cover"].toString().endsWith("/covers/one.png"));
        QCOMPARE(one["played"].toLongLong(),
                 QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5)).toSecsSinceEpoch()); // local time
        QVERIFY(games.usesRunCommand("exe:One.exe"));
        QCOMPARE(game(games, "exe:Two.exe")["name"].toString(), "Two");
    }

    void epicLauncherGames()
    {
        const auto item = [](const char *app, const char *main, const char *category, const char *incomplete) {
            return QString(R"({"AppName":"%1","MainGameAppName":"%2","DisplayName":"Game %1","LaunchExecutable":"Bin/%1.exe",
                               "InstallLocation":"D:\\Games\\%1","AppCategories":["public","%3"],"bIsIncompleteInstall":%4})")
                .arg(app, main, category, incomplete).toUtf8();
        };
        // One in the usual prefix, one in a prefix of Proton
        const QString manifests = "drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests/";
        put(".wine/" + manifests + "1.item", item("a", "a", "games", "false"));
        put(".wine/" + manifests + "2.item", item("addition", "a", "games", "false"));
        put(".wine/" + manifests + "3.item", item("engine", "engine", "engines", "false"));
        put(".wine/" + manifests + "4.item", item("half", "half", "games", "true"));
        put(".wine/" + manifests + "5.item", "nonsense");
        put("Games/epic/pfx/" + manifests + "1.item", item("b", "", "games", "false"));
        put("Games/disk/Games/a/A/Binaries/Win64/A-Win64-Shipping.exe");
        QDir(m_home.path()).mkpath(".wine/dosdevices");
        QVERIFY(QFile::link(m_home.path() + "/Games/disk", m_home.path() + "/.wine/dosdevices/d:"));
        const Games games;
        QCOMPARE(games.library().size(), 2);
        QCOMPARE(game(games, "exe:a.exe")["name"].toString(), "Game a");
        QCOMPARE(game(games, "exe:b.exe")["launcher"].toString(), "Epic Games Launcher");
        QCOMPARE(games.otherPrograms().value("exe:a.exe"), QStringList {"A-Win64-Shipping.exe"});
    }

    void xodusGames()
    {
        put(".config/xodus-nexus/launcher-state.json", R"({"games":[
            {"title":"Ready","path":"/data/Ready","executable":"Bin\\Ready.exe","installState":"ready",
             "launchTools":{"launchOptions":"nvapp-run %command%"}},
            {"title":"Half","path":"/data/Half","executable":"Half.exe","installState":"incomplete"},
            {"title":"Unknown","path":"/data/Unknown","installState":"imported"}]})");
        const Games games;
        QCOMPARE(games.library().size(), 1);
        QCOMPARE(game(games, "exe:Ready.exe")["launcher"].toString(), "Xodus Nexus");
        QVERIFY(games.usesRunCommand("exe:Ready.exe"));
    }

    void sameGameInTwoLaunchers()
    {
        put(".local/share/faugus-launcher/games.json", R"([{"title":"Game","path":"/data/game.EXE"}])");
        put(".config/xodus-nexus/launcher-state.json",
            R"({"games":[{"title":"Game","path":"/data","executable":"Game.exe","installState":"ready"},
                         {"title":"Another","path":"/data","executable":"Game.exe","installState":"ready"}]})");
        const Games games;
        QCOMPARE(games.library().size(), 1);
        const QVariantMap entry = games.library().first().toMap();
        QCOMPARE(entry["name"].toString(), "Game / Another");
        QCOMPARE(entry["launcher"].toString(), "Faugus Launcher / Xodus Nexus");
    }

    void otherPrograms()
    {
        Profiles p({7});
        p.setOtherPrograms({{"exe:Start.exe", {"Game-Win64-Shipping.exe", "Own.exe"}}, {"exe:Unused.exe", {"Other.exe"}}});
        p.set("global", "fpsLimit", 100);
        p.set("exe:Start.exe", "fpsLimit", 60);
        p.set("exe:Start.exe", "sharpening", 30);
        p.set("exe:own.exe", "fpsLimit", 30);
        QCOMPARE(read(p, "", "start.exe").fpsLimit, 60);
        QCOMPARE(read(p, "", "game-win64-shipping.exe").fpsLimit, 60);
        QCOMPARE(read(p, "", "own.exe").fpsLimit, 30); // has settings of its own
        QCOMPARE(read(p, "", "other.exe").fpsLimit, 100);
        p.writeFiles();
        QVERIFY(file(".config/nvapp/env/exe-Game-Win64-Shipping.exe.env").contains("__GL_SHARPEN_VALUE=30\n"));
        QVERIFY(p.driverProfiles().contains("Game-Win64-Shipping.exe"));
        p.resetAll("exe:Start.exe");
        QCOMPARE(read(p, "", "game-win64-shipping.exe").fpsLimit, 100);
    }

    void runningGames()
    {
        put(".config/xodus-nexus/launcher-state.json",
            R"({"games":[{"title":"Game","path":"$HOME/Games/Game","executable":"Start.exe","installState":"ready"}]})");
        put("Games/Game/Project/Binaries/WinGDK/Project-WinGDK-Shipping.exe");
        Games games;
        const auto running = [&](const char *process, quint32 steamAppId) {
            SessionData data {};
            data.magic = kSessionMagic;
            data.pid = quint32(QCoreApplication::applicationPid());
            data.steamAppId = steamAppId;
            data.frames = 10;
            std::fill(std::begin(data.frameTimeUs), std::end(data.frameTimeUs), 10000);
            timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            data.lastPresentNs = quint64(now.tv_sec) * 1000000000ull + quint64(now.tv_nsec);
            strncpy(data.process, process, sizeof(data.process) - 1);
            put(".cache/nvapp/sessions/1", QByteArray(reinterpret_cast<const char *>(&data), sizeof(data)));
            QSignalSpy spy(&games, &Games::runningChanged);
            spy.wait(2000);
            return games.running().value(0).toMap();
        };
        QCOMPARE(running("start.exe", 0)["id"].toString(), "exe:Start.exe");
        // Proton sets an app id for games from other stores
        const QVariantMap drawn = running("project-wingdk-shipping.exe", 1234);
        QCOMPARE(drawn["id"].toString(), "exe:Start.exe");
        QCOMPARE(drawn["name"].toString(), "Game");
        QCOMPARE(running("unknown", 1234)["id"].toString(), "steam:1234");
        QCOMPARE(running("unknown", 0)["id"].toString(), "exe:unknown");
        QDir(m_home.path() + "/.cache").removeRecursively();
    }

    void displays()
    {
        const QVariantList list = Displays::parse(R"({"outputs":[
            {"name":"DP-1","connected":true,"enabled":true,"priority":1,"currentModeId":"2","vrrPolicy":2,"hdr":false,
             "brightness":0.5,"scale":1.25,"sizeMM":{"width":600,"height":340},"modes":[
              {"id":"1","refreshRate":59.95,"size":{"width":2560,"height":1440}},
              {"id":"2","refreshRate":143.9,"size":{"width":2560,"height":1440}},
              {"id":"3","refreshRate":60,"size":{"width":3840,"height":2160}}]},
            {"name":"HDMI-1","connected":true,"enabled":false,"modes":[]}]})");
        QCOMPARE(list.size(), 1);
        const QVariantMap d = list[0].toMap();
        QCOMPARE(d["inches"].toInt(), 27);
        QCOMPARE(d["resolution"].toString(), "2560 × 1440");
        QCOMPARE(d["vrr"].toString(), "automatic");
        QVERIFY(d["main"].toBool());
        const QVariantList sizes = d["resolutions"].toList();
        QCOMPARE(sizes[0].toMap()["value"].toString(), "3840 × 2160");
        const QVariantList rates = sizes[1].toMap()["rates"].toList();
        QCOMPARE(rates[0].toMap()["label"].toString(), "144 Hz");
        QCOMPARE(rates[1].toMap()["value"].toString(), "1");
        QVERIFY(Displays::parse("nonsense").isEmpty());
    }

    void changelog()
    {
        const QVariantList notes = Driver::parseChangelog(
            "2020-03-01 version 100.30\n\n2020-02-01 version 100.20.01\n\n    * First line\n      goes on.\n\n"
            "    * Second:\n\n      https://example.com\n\n======== Release 90 Entries ========\n\n"
            "2020-01-01 version 90.10\n\n    * Old\n", 4);
        QCOMPARE(notes.size(), 2); // a release without entries is left out
        QCOMPARE(notes[0].toMap()["items"].toStringList(),
                 (QStringList {"First line goes on.", "Second: https://example.com"}));
        QCOMPARE(notes[1].toMap()["version"].toString(), "90.10");
    }
};

QTEST_GUILESS_MAIN(UnitTest)
#include "unittest.moc"
