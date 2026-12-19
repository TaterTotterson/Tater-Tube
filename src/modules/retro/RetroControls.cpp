#include "RetroControls.h"
#include "RetroBackend.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>

namespace {
QString settingsFile(const QString &root)
{
    return QDir(root).filePath("retroarch/movement.json");
}

QJsonObject readObject(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

QString preferenceKey(const QString &system, const QString &game)
{
    return game.isEmpty() ? system : system + "/" + game;
}

bool digitalPad(const QString &system)
{
    // These launch with a digital controller. Some cores still poll the
    // analog API for unused peripherals, defeating RetroArch's auto mode.
    static const QSet<QString> digital{
        "3do", "jaguar", "neogeocd", "pcecd", "pcfx", "atari2600", "atari7800",
        "lynx", "coleco", "odyssey2", "nes", "sg1000", "sms", "gamegear",
        "genesis", "segacd", "sega32x", "gb", "gbc", "gba", "pokemonmini",
        "snes", "snesmsu1", "satellaview", "pce", "supergrafx", "virtualboy",
        "wonderswan", "ngp", "neogeo", "psx"
    };
    return digital.contains(system);
}

QStringList modes(const QString &system)
{
    if (system == "psx") return {"dpad", "dualshock"};
    if (digitalPad(system)) return {"dpad", "separate"};
    return {"auto", "dpad", "stick", "separate"};
}

QString defaultMode(const QJsonObject &prefs, const QString &system)
{
    const auto options = modes(system);
    const auto mode = prefs.value(system).toString();
    return options.contains(mode) ? mode : options.first();
}

struct Binding {
    QString button, axis;
    bool empty() const { return button.isEmpty() && axis.isEmpty(); }
};

using Bindings = QMap<QString, Binding>;

void setInput(Binding &b, const QString &type, const QString &value)
{
    static const QRegularExpression button(R"(^(?:[0-9]+|h[0-9]+(?:up|down|left|right))$)");
    static const QRegularExpression axis(R"(^[+-][0-9]+$)");
    if (type == "btn" && button.match(value).hasMatch()) b.button = value;
    if (type == "axis" && axis.match(value).hasMatch()) b.axis = value;
}

// muOS exposes extra system keys to SDL. Its udev button numbers can
// differ, so translate remapped controls through the device's native slots.
Bindings deviceBindings(const QString &path, QString *reserved)
{
    Bindings result;
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) return result;
    static const QRegularExpression key(R"(^input_player1_(\w+)_(btn|axis)$)");
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        const int eq = line.indexOf('=');
        if (eq < 1) continue;
        const auto name = line.left(eq).trimmed();
        const auto value = line.mid(eq + 1).trimmed().remove('"');
        if (name == "input_player1_reserved_device") *reserved = value;
        const auto match = key.match(name);
        if (match.hasMatch())
            setInput(result[match.captured(1)], match.captured(2), value);
    }
    return result;
}

Bindings playerBindings(const QVariantMap &profile, const Bindings &native)
{
    static const QMap<QString, QString> slotsByToken{
        {"a","b"}, {"b","a"}, {"x","y"}, {"y","x"}, {"back","select"}, {"start","start"},
        {"dpup","up"}, {"dpdown","down"}, {"dpleft","left"}, {"dpright","right"},
        {"leftshoulder","l"}, {"rightshoulder","r"}, {"lefttrigger+","l2"}, {"righttrigger+","r2"},
        {"leftstick","l3"}, {"rightstick","r3"}, {"leftx-","l_x_minus"}, {"leftx+","l_x_plus"},
        {"lefty-","l_y_minus"}, {"lefty+","l_y_plus"}, {"rightx-","r_x_minus"}, {"rightx+","r_x_plus"},
        {"righty-","r_y_minus"}, {"righty+","r_y_plus"}
    };
    const auto saved = profile.value("bindings").toMap();
    Bindings result;
    for (const auto &key : slotsByToken) {
        const auto binding = saved.value(key).toMap();
        const auto token = binding.value("inputToken").toString();
        // Raw handheld layouts lack semantic SDL names. Preserve firmware
        // defaults there, including the real right stick and button triggers.
        if (!native.isEmpty() && (saved.isEmpty() || token.startsWith("joy_")))
            result[key] = native.value(key);
        else if (!native.isEmpty() && slotsByToken.contains(token))
            result[key] = native.value(slotsByToken.value(token));
        else
            setInput(result[key], binding.value("retroType").toString(), binding.value("retroValue").toString());
    }
    return result;
}

void bindStick(Bindings &bindings, bool stickOnly)
{
    static const QMap<QString, QString> directions{
        {"up","l_y_minus"}, {"down","l_y_plus"}, {"left","l_x_minus"}, {"right","l_x_plus"}
    };
    for (auto it = directions.cbegin(); it != directions.cend(); ++it) {
        auto &stick = bindings[it.value()];
        auto &pad = bindings[it.key()];
        if (!stickOnly && !stick.empty()) continue;
        // Each RetroArch direction has one axis and one button/hat slot.
        // Keep the real analog range. Never overwrite a custom binding.
        if ((!pad.button.isEmpty() && !stick.button.isEmpty() && pad.button != stick.button)
            || (!pad.axis.isEmpty() && !stick.axis.isEmpty() && pad.axis != stick.axis)) continue;
        if (!pad.button.isEmpty()) stick.button = pad.button;
        if (!pad.axis.isEmpty()) stick.axis = pad.axis;
        if (stickOnly) pad = {};
    }
}
}

QVariantMap RetroBackend::movementOptions(const QString &system, const QString &game) const
{
    if (!systemById(system) || (!game.isEmpty() && !GameServer::validId(game))) return {};
    const auto prefs = readObject(settingsFile(m_dataRoot));
    auto choices = modes(system);
    const auto systemMode = defaultMode(prefs, system);
    if (!game.isEmpty()) choices.prepend("inherit");
    const auto selected = prefs.value(preferenceKey(system, game)).toString();
    return {{"choices", choices}, {"systemMode", systemMode},
            {"selected", choices.contains(selected) ? selected : choices.first()}};
}

bool RetroBackend::saveMovement(const QString &system, const QString &game, const QString &mode)
{
    const auto choices = movementOptions(system, game).value("choices").toStringList();
    if (!choices.contains(mode)) return false;
    const QString path = settingsFile(m_dataRoot);
    auto prefs = readObject(path);
    const auto key = preferenceKey(system, game);
    if (mode == choices.first()) prefs.remove(key);
    else prefs.insert(key, mode);
    QSaveFile file(path);
    const auto bytes = QJsonDocument(prefs).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

void RetroControls::write(QTextStream &out, const QString &dataRoot, const QString &system,
                          const QString &game, const QString &core, const QString &devicePath)
{
    const auto prefs = readObject(settingsFile(dataRoot));
    auto mode = prefs.value(preferenceKey(system, game)).toString();
    if (!modes(system).contains(mode)) mode = defaultMode(prefs, system);
    // RetroArch 1 follows the core's analog requests, 3 forces digital
    // directions even when a core reads both. DualShock needs native axes.
    const int analogDpad = mode == "dpad" ? 3 : mode == "auto" ? 1 : 0;
    // RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 0 or 1) varies by PS1 core.
    const int device = mode != "dualshock" ? 1
        : QFileInfo(core).fileName().startsWith("swanstation") ? 261 : 517;

    const auto mapping = readObject(QDir(dataRoot).filePath("controller-map.json")).toVariantMap();
    const auto players = mapping.value("players").toList();
    QString reserved;
    const auto native = deviceBindings(devicePath, &reserved);
    int unused = 0;
    for (const auto &p : players) unused = qMax(unused, p.toMap().value("joystick_index").toInt() + 1);
    const bool autodetect = players.isEmpty() && mapping.value("bindings").toMap().isEmpty() && native.isEmpty();
    out << "input_driver = \"udev\"\ninput_joypad_driver = \"udev\"\n"
        << "input_remap_binds_enable = \"true\"\n"
        << "input_autodetect_enable = \"" << (autodetect ? "true" : "false") << "\"\n";
    // RetroArch reads the alternate button only when the axis is centered.
    // Filter small amounts of idle drift for the shared stick layout.
    if (mode == "stick") out << "input_analog_deadzone = \"0.15\"\n";
    for (int player = 1; player <= 4; ++player) {
        const auto profile = players.isEmpty() ? mapping : players.value(player - 1).toMap();
        const int index = players.isEmpty() ? player - 1
            : profile.isEmpty() ? unused++ : profile.value("joystick_index").toInt();
        const QString prefix = QStringLiteral("input_player%1_").arg(player);
        out << "input_libretro_device_p" << player << " = \"" << device << "\"\n"
            << "input_device_p" << player << " = \"1\"\n"
            << prefix << "analog_dpad_mode = \"" << analogDpad << "\"\n";
        const auto name = profile.value("name").toString();
        const bool onboard = !native.isEmpty() && (name == "muOS-Keys"
            || (!reserved.isEmpty() && name == reserved) || (name.isEmpty() && index == 0));
        if (player == 1 && !native.isEmpty() && !onboard)
            out << prefix << "device_reservation_type = \"0\"\n" << prefix << "reserved_device = \"\"\n";
        out << prefix << "joypad_index = \"" << index << "\"\n";
        if (profile.value("bindings").toMap().isEmpty() && !onboard) continue;
        auto bindings = playerBindings(profile, onboard ? native : Bindings{});
        if (mode == "stick" || mode == "auto") bindStick(bindings, mode == "stick");
        for (auto it = bindings.cbegin(); it != bindings.cend(); ++it) {
            const auto &b = it.value();
            out << prefix << it.key() << "_btn = \"" << (b.button.isEmpty() ? "nul" : b.button) << "\"\n"
                << prefix << it.key() << "_axis = \"" << (b.axis.isEmpty() ? "nul" : b.axis) << "\"\n";
        }
    }
}
