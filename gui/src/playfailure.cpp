// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "playfailure.h"

#include <QCoreApplication>

#include <optional>

namespace play = libchiaking::play;
using libchiaking::consoles::Unreachable;
using Cause = play::EndReason::Cause;
using Quit = play::ConsoleQuit::Reason;

namespace
{
	struct PlayFailure
	{
		Q_DECLARE_TR_FUNCTIONS(PlayFailure)

		public:
			static QString Refused() { return tr("The console refused the connection. Check that Remote Play is turned on in the console's settings."); }
			static QString InUse() { return tr("Someone is already using Remote Play on this console. End that session and try again."); }
			static QString Version() { return tr("The console expects another Remote Play version. Update the console and chiaki-ng, then try again."); }
			static QString Pairing() { return tr("The console no longer accepts this registration. Remove the console and register it again."); }
			static QString NotReady() { return tr("The console didn't get ready for Remote Play. If it was resting, give it a moment and try again."); }
			static QString Lost() { return tr("The connection to the console was lost. Check your network and try again."); }
			static QString Local() { return tr("The console wasn't found on your network. Make sure it's on and on the same network, then try again."); }
			static QString Network() { return tr("Your network couldn't be reached. Check your connection and try again."); }
			static QString Resources() { return tr("chiaki-ng ran out of network connections. Quit and reopen the app, then try again."); }

			static QString Of(Cause cause);
			static QString Of(Quit reason);
			static QString Of(play::ConnectStep step);
	};
}

QString PlayFailure::Of(Cause cause)
{
	switch(cause)
	{
		case Cause::connection_lost:
			return Lost();
		case Cause::pairing_rejected:
			return Pairing();
		case Cause::unpaired_console:
			return tr("PlayStation Network connected to a PS4 that isn't registered here. Register that PS4 at home first, or make this one the primary PS4 of your account.");
		case Cause::session_request_connection_refused:
		case Cause::control_connection_refused:
		case Cause::control_refused:
		case Cause::session_request_refused:
			return Refused();
		case Cause::session_request_in_use:
			return InUse();
		case Cause::session_request_version_mismatch:
			return Version();
		case Cause::control_network_failure:
		case Cause::control_timeout:
		case Cause::session_request_network_failure:
		case Cause::session_request_timeout:
			return NotReady();
		case Cause::control_truncated:
		case Cause::control_invalid_response:
		case Cause::control_too_large:
		case Cause::control_failed:
		case Cause::control_handoff_failure:
		case Cause::session_request_truncated:
		case Cause::session_request_invalid_response:
		case Cause::session_request_too_large:
			return tr("The console's answer couldn't be understood. Restart the console and try again.");
		case Cause::route_failed:
			return tr("No way to reach the console over the internet worked. Check the network at both ends and try again.");
		case Cause::resource_exhausted:
			return Resources();
		case Cause::invalid_preferences:
			return tr("The stream settings were refused. Choose another resolution, frame rate or codec in the settings.");
		case Cause::login_pin_rejected:
			return tr("The console refused the login PIN. Try again with the right one.");
		default:
			return {};
	}
}

QString PlayFailure::Of(Quit reason)
{
	switch(reason)
	{
		case Quit::session_request_unknown:
		case Quit::control_connect_failed:
			return NotReady();
		case Quit::session_request_connection_refused:
		case Quit::control_connection_refused:
			return Refused();
		case Quit::console_in_use:
			return InUse();
		case Quit::remote_play_crashed:
			return tr("Remote Play stopped working on the console. Restart the console and try again.");
		case Quit::remote_play_version_mismatch:
			return Version();
		case Quit::console_disconnected:
			return tr("The console ended the stream. Someone may have started using it, or it lost its network.");
		case Quit::internet_pairing_failed:
			return tr("The console couldn't be registered over the internet. Make sure it's on or resting, then try again.");
		case Quit::time_limit_reached:
			return tr("The time limit for streaming was reached.");
		case Quit::trial_ended:
			return tr("Your game trial has ended.");
		default:
			return {};
	}
}

QString PlayFailureText(const play::StartRefusal &refusal, bool over_internet)
{
	using Kind = play::StartRefusal::Kind;
	switch(refusal.kind())
	{
		case Kind::busy:
			return PlayFailure::tr("The previous stream is still closing. Try again in a moment.");
		case Kind::not_paired:
			// Over the internet the console is registered first, so it's that which failed
			if(over_internet)
				return PlayFailure::Of(Quit::internet_pairing_failed);
			return PlayFailure::tr("This console isn't registered here. Register it and try again.");
		case Kind::console_unreachable:
			if(refusal.unreachable() == Unreachable::network)
				return PlayFailure::Network();
			return over_internet
				? PlayFailure::tr("The console couldn't be reached over the internet. Make sure it's on or resting with Remote Play allowed, then try again.")
				: PlayFailure::Local();
		case Kind::remote_play_disabled:
			return PlayFailure::tr("Remote Play is turned off for this console. Turn it on in the console's settings under System > Remote Play.");
		case Kind::sign_in_expired:
		case Kind::needs_psn_sign_in:
			return PlayFailure::tr("Sign in to PlayStation Network again to play over the internet.");
		case Kind::invalid_preferences:
			return PlayFailure::Of(Cause::invalid_preferences);
		case Kind::host_refused:
			return PlayFailure::tr("The stream couldn't start on this device. Close other apps and try again.");
		case Kind::launch_refused:
		case Kind::cancelled:
			break;
	}
	return {};
}

QString PlayFailureText(const play::Outcome &outcome)
{
	if(outcome.was_left() || outcome.succeeded())
		return {};
	// These say more than the reason the console gave with them
	if(outcome.cause() == Cause::pairing_rejected || outcome.cause() == Cause::unpaired_console || outcome.cause() == Cause::connection_lost)
		return PlayFailure::Of(*outcome.cause());
	if(outcome.quit())
	{
		const Quit reason = outcome.quit()->reason();
		if(const QString text = PlayFailure::Of(reason); !text.isEmpty())
			return text;
		if(!outcome.quit()->is_error())
			return {};
	}
	if(outcome.cause())
		if(const QString text = PlayFailure::Of(*outcome.cause()); !text.isEmpty())
			return text;
	if(outcome.media_fault())
		return PlayFailure::tr("The picture or sound couldn't be played. Try another codec or hardware decoder in the settings.");
	return PlayFailure::tr("The stream stopped unexpectedly. Try again.");
}

QString PlayFailure::Of(play::ConnectStep step)
{
	using Step = play::ConnectStep;
	switch(step)
	{
		case Step::finding_console:
			return tr("Finding the console");
		case Step::opening_account_session:
			return tr("Opening the account session");
		case Step::waking_console:
			return tr("Waking the console");
		case Step::pairing:
			return tr("Registering with the console");
		case Step::reaching_console:
			return tr("Reaching the console");
		case Step::opening_stream_route:
			return tr("Opening the stream route");
		case Step::requesting_session:
			return tr("Requesting the session");
		case Step::opening_control:
			return tr("Opening the control connection");
		case Step::measuring_connection:
			return tr("Measuring the connection");
		case Step::starting_stream:
			return tr("Starting the stream");
	}
	return {};
}

QString ConnectStepText(play::ConnectStep step) { return PlayFailure::Of(step); }

int ConnectStageOf(play::ConnectStep step)
{
	using Step = play::ConnectStep;
	switch(step)
	{
		case Step::requesting_session:
			return 1;
		case Step::opening_control:
		case Step::opening_stream_route:
		case Step::measuring_connection:
			return 2;
		case Step::starting_stream:
			return 3;
		default:
			return 0;
	}
}
