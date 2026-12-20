// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "controllerartwork.h"

#include <QCoreApplication>

struct Tr
{
	Q_DECLARE_TR_FUNCTIONS(ControllerArtwork)
};

static const ControllerArtwork dualsense{ControllerFamily::PlayStation, "qrc:/icons/controllers/binding-dualsense.png", 1200.0 / 804, {
	{"a", {0.809, 0.407}}, {"b", {0.884, 0.296}}, {"x", {0.735, 0.296}}, {"y", {0.809, 0.186}},
	{"back", {0.264, 0.128}}, {"guide", {0.495, 0.495}}, {"start", {0.733, 0.120}},
	{"leftstick", {0.337, 0.500}}, {"rightstick", {0.661, 0.500}}, {"leftshoulder", {0.238, 0.067}}, {"rightshoulder", {0.761, 0.067}},
	{"dpup", {0.186, 0.212}}, {"dpdown", {0.186, 0.376}}, {"dpleft", {0.130, 0.295}}, {"dpright", {0.243, 0.295}},
	{"misc1", {0.499, 0.580}}, {"touchpad", {0.499, 0.189}}, {"lefttrigger", {0.171, 0.033}}, {"righttrigger", {0.828, 0.033}}}};

static const ControllerArtwork dualshock4{ControllerFamily::PlayStation, "qrc:/icons/controllers/binding-dualshock4.png", 1200.0 / 758, {
	{"a", {0.802, 0.402}}, {"b", {0.875, 0.288}}, {"x", {0.732, 0.288}}, {"y", {0.802, 0.178}},
	{"back", {0.305, 0.136}}, {"guide", {0.498, 0.505}}, {"start", {0.697, 0.136}},
	{"leftstick", {0.338, 0.488}}, {"rightstick", {0.653, 0.488}}, {"leftshoulder", {0.217, 0.055}}, {"rightshoulder", {0.783, 0.055}},
	{"dpup", {0.200, 0.211}}, {"dpdown", {0.200, 0.372}}, {"dpleft", {0.150, 0.290}}, {"dpright", {0.250, 0.290}},
	{"touchpad", {0.500, 0.198}}, {"lefttrigger", {0.125, 0.029}}, {"righttrigger", {0.875, 0.029}}}};

static const ControllerArtwork xbox{ControllerFamily::Xbox, "qrc:/icons/controllers/binding-xbox.png", 1200.0 / 845, {
	{"a", {0.747, 0.376}}, {"b", {0.813, 0.285}}, {"x", {0.683, 0.285}}, {"y", {0.747, 0.193}},
	{"back", {0.428, 0.281}}, {"guide", {0.500, 0.144}}, {"start", {0.569, 0.281}},
	{"leftstick", {0.249, 0.288}}, {"rightstick", {0.627, 0.494}}, {"leftshoulder", {0.292, 0.054}}, {"rightshoulder", {0.707, 0.054}},
	{"dpup", {0.370, 0.439}}, {"dpdown", {0.370, 0.581}}, {"dpleft", {0.321, 0.509}}, {"dpright", {0.419, 0.509}},
	{"misc1", {0.499, 0.358}}, {"lefttrigger", {0.223, 0.066}}, {"righttrigger", {0.777, 0.066}}}};

static const ControllerArtwork pro_controller{ControllerFamily::Nintendo, "qrc:/icons/controllers/binding-pro-controller.png", 1200.0 / 841, {
	{"a", {0.755, 0.403}}, {"b", {0.832, 0.310}}, {"x", {0.682, 0.310}}, {"y", {0.755, 0.217}},
	{"back", {0.381, 0.206}}, {"guide", {0.570, 0.310}}, {"start", {0.620, 0.206}},
	{"leftstick", {0.235, 0.310}}, {"rightstick", {0.628, 0.494}}, {"leftshoulder", {0.177, 0.087}}, {"rightshoulder", {0.824, 0.087}},
	{"dpup", {0.352, 0.430}}, {"dpdown", {0.352, 0.568}}, {"dpleft", {0.302, 0.498}}, {"dpright", {0.401, 0.498}},
	{"misc1", {0.431, 0.310}}, {"lefttrigger", {0.258, 0.030}}, {"righttrigger", {0.743, 0.030}}}};

// The Xbox outline without its maker's button
static const ControllerArtwork generic = [] {
	ControllerArtwork artwork = xbox;
	artwork.family = ControllerFamily::Generic;
	artwork.picture = "qrc:/icons/controllers/binding-generic.png";
	artwork.spots.remove("guide");
	return artwork;
}();

const ControllerArtwork &ControllerArtwork::For(const QString &vidpid, const QString &name)
{
	const QString vendor = vidpid.section(':', 0, 0).toLower();
	const QString product = vidpid.section(':', 1).toLower();
	const auto called = [&name](const char *text) { return name.contains(QLatin1String(text), Qt::CaseInsensitive); };
	if((vendor == "0x054c" && (product == "0x0ce6" || product == "0x0df2")) || called("dualsense") || called("ps5"))
		return dualsense;
	if(vendor == "0x054c" || called("dualshock") || called("playstation") || called("ps4") || called("ps3"))
		return dualshock4;
	if(vendor == "0x057e" || called("pro controller") || called("nintendo") || called("switch"))
		return pro_controller;
	if(vendor == "0x045e" || called("xbox") || called("x-box"))
		return xbox;
	return generic;
}

std::optional<QPointF> ControllerArtwork::Find(const QString &spot) const
{
	const auto it = spots.constFind(spot);
	return it == spots.cend() ? std::nullopt : std::optional(*it);
}

QString ControllerSpot::Of(const QString &key, ControllerFamily family, bool by_label)
{
	if(family != ControllerFamily::Nintendo || !by_label)
		return key;
	static const QHash<QString, QString> swapped = {{"a", "b"}, {"b", "a"}, {"x", "y"}, {"y", "x"}};
	return swapped.value(key, key);
}

QString ControllerSpot::Name(const QString &spot, ControllerFamily family)
{
	struct Names
	{
		QString playstation, xbox, nintendo, generic;
	};
	const QString guide = Tr::tr("Home");
	const QHash<QString, Names> names = {
		{"a", {Tr::tr("Cross"), "A", "B", "A"}},
		{"b", {Tr::tr("Circle"), "B", "A", "B"}},
		{"x", {Tr::tr("Square"), "X", "Y", "X"}},
		{"y", {Tr::tr("Triangle"), "Y", "X", "Y"}},
		{"back", {Tr::tr("Create"), Tr::tr("View"), Tr::tr("Minus"), Tr::tr("Back")}},
		{"guide", {Tr::tr("PS"), Tr::tr("Xbox"), guide, guide}},
		{"start", {Tr::tr("Options"), Tr::tr("Menu"), Tr::tr("Plus"), Tr::tr("Start")}},
		{"leftstick", {"L3", "LS", Tr::tr("Left Stick"), "LS"}},
		{"rightstick", {"R3", "RS", Tr::tr("Right Stick"), "RS"}},
		{"leftshoulder", {"L1", "LB", "L", "LB"}},
		{"rightshoulder", {"R1", "RB", "R", "RB"}},
		{"lefttrigger", {"L2", "LT", "ZL", "LT"}},
		{"righttrigger", {"R2", "RT", "ZR", "RT"}},
		{"misc1", {Tr::tr("Mute"), Tr::tr("Share"), Tr::tr("Capture"), Tr::tr("Extra")}}};
	const auto it = names.constFind(spot);
	if(it != names.cend())
	{
		switch(family)
		{
			case ControllerFamily::PlayStation: return it->playstation;
			case ControllerFamily::Xbox: return it->xbox;
			case ControllerFamily::Nintendo: return it->nintendo;
			case ControllerFamily::Generic: return it->generic;
		}
	}
	const QHash<QString, QString> shared = {
		{"dpup", Tr::tr("D-Pad Up")}, {"dpdown", Tr::tr("D-Pad Down")}, {"dpleft", Tr::tr("D-Pad Left")}, {"dpright", Tr::tr("D-Pad Right")},
		{"paddle1", Tr::tr("Right Paddle")}, {"paddle2", Tr::tr("Left Paddle")}, {"paddle3", Tr::tr("Right Paddle 2")}, {"paddle4", Tr::tr("Left Paddle 2")},
		{"touchpad", Tr::tr("Touchpad")}, {"leftx", Tr::tr("Left Stick X")}, {"lefty", Tr::tr("Left Stick Y")},
		{"rightx", Tr::tr("Right Stick X")}, {"righty", Tr::tr("Right Stick Y")}};
	return shared.value(spot);
}

QString ControllerSpot::Symbol(const QString &spot, ControllerFamily family)
{
	if(spot == "dpup" || spot == "dpdown" || spot == "dpleft" || spot == "dpright")
		return spot.mid(2);
	if(spot != "a" && spot != "b" && spot != "x" && spot != "y")
		return {};
	if(family != ControllerFamily::PlayStation)
		return Name(spot, family);
	static const QHash<QString, QString> shapes = {{"a", "cross"}, {"b", "circle"}, {"x", "square"}, {"y", "triangle"}};
	return shapes.value(spot);
}
