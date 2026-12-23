#pragma once

#include "opentv/dvb/SatelliteCable.hpp"

#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

#include <optional>

class QSettings;

// The stored configuration of the tuners: whether each is enabled, how its
// cable is connected (its own, shared through a splitter with another tuner,
// or a separate cable set up like another tuner's), how the cable distributes
// satellites (DiSEqC, Unicable, JESS), and which satellites it reaches.
// Settings are keyed by a hash of the frontend path; tuners are addressed by
// their index in the current frontend list.
class TunerSettings
{
public:
	// Option names, also used as the keys staged by the settings page.
	static inline const QString Connection {QStringLiteral("connection")};
	static inline const QString ConnectionTuner {QStringLiteral("connectionTuner")};
	static inline const QString Distribution {QStringLiteral("distribution")};
	static inline const QString UserBand {QStringLiteral("userBand")};
	static inline const QString UserBandFrequency {QStringLiteral("userBandFrequency")};
	static inline const QString Pin {QStringLiteral("pin")};

	explicit TunerSettings(QSettings& settings);

	// The frontend paths, in tuner index order.
	void setFrontends(QStringList frontendPaths);
	[[nodiscard]] int count() const;
	[[nodiscard]] QString settingsId(int tunerIndex) const;

	[[nodiscard]] bool enabled(int tunerIndex) const;
	// "own", "shared" or "same".
	[[nodiscard]] QString connection(int tunerIndex) const;
	// The tuner a shared or same connection follows, or -1.
	[[nodiscard]] int connectionTuner(int tunerIndex) const;
	// "diseqc", "unicable" or "jess", of this tuner's own setup.
	[[nodiscard]] QString distribution(int tunerIndex) const;
	// 1-based user band, its frequency in MHz, and the PIN or -1.
	[[nodiscard]] int userBand(int tunerIndex) const;
	[[nodiscard]] int userBandFrequency(int tunerIndex) const;
	[[nodiscard]] int pin(int tunerIndex) const;
	// One of the options above by name, for the settings page.
	[[nodiscard]] QVariant option(int tunerIndex, const QString& name) const;
	// The stored satellite input and scan bands of this tuner's own setup.
	[[nodiscard]] QString satellitePort(int tunerIndex, int position) const;
	[[nodiscard]] bool scanInputEnabled(int tunerIndex, int position, const QString& input) const;

	// The tuner whose satellites, distribution and scan bands apply: the
	// followed tuner for shared and same connections, otherwise itself.
	[[nodiscard]] int setupTuner(int tunerIndex) const;
	// How the tuner reaches a satellite, or none if it does not.
	[[nodiscard]] std::optional<opentv::SatelliteRouting> routing(int tunerIndex, int position) const;
	// Tuners with the same cable group share one cable through a splitter.
	[[nodiscard]] QString cableGroup(int tunerIndex) const;
	// Whether the scan bands of the tuner's setup include a transponder.
	[[nodiscard]] bool transponderScanEnabled(
		int tunerIndex,
		int position,
		unsigned int frequencyKhz,
		int polarization) const;

	// The usual frequency of a user band, in MHz, or 0 when it has none.
	[[nodiscard]] static int defaultUserBandFrequency(int userBand);
	// The number of user bands of a distribution, 0 for DiSEqC.
	[[nodiscard]] static int userBandCount(const QString& distribution);
	// The satellite input names a distribution offers, in order: "Direct"
	// and "A"–"D" for DiSEqC, "A" and "B" for Unicable, "1"–"64" for JESS.
	[[nodiscard]] static QStringList satelliteInputs(const QString& distribution);
	// How a stored input reads with a distribution, as one of its input
	// names, or "Disabled" when it reaches no input.
	[[nodiscard]] static QString satelliteInputName(const QString& port, const QString& distribution);

	// Validates and stores staged changes, keyed like the settings page
	// stages them: tunerStates "<tuner>", ports "<tuner>/<position>",
	// scanInputs "<tuner>/<position>/<input>", options "<tuner>/<option>".
	// Returns an error message, empty on success.
	[[nodiscard]] QString apply(
		const QVariantMap& tunerStates,
		const QVariantMap& ports,
		const QVariantMap& scanInputs,
		const QVariantMap& options);

private:
	[[nodiscard]] QString key(int tunerIndex, const QString& name) const;
	[[nodiscard]] QVariant storedOption(int tunerIndex, const QString& name) const;

	QSettings& _settings;
	QStringList _frontendPaths;
	QStringList _settingsIds;
};
