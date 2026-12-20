// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STREAMLIFECYCLE_H
#define CHIAKI_STREAMLIFECYCLE_H

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// Decides what follows a stream: another one, its message, the main window or the end of the app.
// It only keeps track; the backend does what it says.
class StreamLifecycle
{
	public:
		enum class Next
		{
			Nothing,
			// Stream from the same console again
			Again,
			// The same after the computer slept, when the network may not be back yet
			Resume,
			// Close the app, at once or when nobody dismissed the notice
			Quit,
			QuitAfterNotice
		};

		enum class Close
		{
			Window,
			Stop,
			Ask,
			// The stream ends and the console goes into rest mode
			Rest
		};

		enum class OnClose { Ask, Rest, Stop };

		// What an ended stream left for the player to read
		enum class Message { None, Failure, Notice };

		// How long a notice is up before the app closes by itself, and how long a failure is
		static constexpr int notice_ms = 8000;
		static constexpr int failure_ms = 120000;

		// For --exit-app-on-stream-exit and for a stream from the command line
		void SetQuitsAfterStream(bool quits) { quits_after_stream = quits; }

		// Stream again with changes, a list of {setting, value}, or with those still being tried.
		// False when that's already under way.
		bool Restart(const QVariantList &changes = {});
		// The same with the settings as they are saved
		bool RestartWithSaved();
		// Whether another stream follows the one that ends
		bool StreamsAgain() const { return restarting || resuming; }
		// Whether it may start at this moment, which one that waits for the computer to wake may not
		bool StartsNow() const { return restarting || (resuming && awake); }
		// The next stream exists
		void Started();
		void Connected(QObject *settings);
		// The player ended it, so nothing follows
		void Stop();
		Close CloseRequested(bool running, bool connected, OnClose setting);
		void Sleep(bool running);
		// Whether to stream again now. One that is still ending does it when it has.
		// The system can say several times that it is awake, and only the first counts.
		bool Wake(bool running);
		void NoticeShown() { message = Message::Notice; }
		// The app closes once the stream has ended, whatever is left to read, or at once when it takes too long
		void Leave(bool at_once = false);
		Next Ended(bool was_connected, bool failed, bool only_registered);
		// No stream came of it, and the player is told
		void Failed();
		// The message has been read, or nobody did. True when the app closes now.
		bool Dismiss();
		bool QuitPending() const { return quits_after_stream && !registered && message != Message::None; }

		// Whether the next stream takes the window over as it is
		bool KeepsWindow() const { return StreamsAgain() || message == Message::Failure; }
		bool LastConnected() const { return last_connected; }

		bool TriesNewSettings() const { return !chosen.isEmpty(); }
		// Runs make with the chosen settings in place, and then puts back the saved ones
		void WithChosen(QObject *settings, const std::function<void()> &make) const;

	private:
		bool quits_after_stream = false;
		bool restarting = false;
		bool resuming = false;
		bool awake = false;
		// The player ended the stream, which may still take a moment
		bool stopped = false;
		bool leaving = false;
		bool leaves_at_once = false;
		bool last_connected = false;
		// Whether the last session only registered a console, with no stream to quit after
		bool registered = false;
		Message message = Message::None;
		// Settings that are saved once a stream has connected with them
		QVariantMap chosen;
};

#endif // CHIAKI_STREAMLIFECYCLE_H
