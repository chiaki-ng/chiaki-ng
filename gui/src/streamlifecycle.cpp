// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "streamlifecycle.h"

#include <utility>

bool StreamLifecycle::Restart(const QVariantList &changes)
{
	if(restarting || leaving)
		return false;
	restarting = true;
	stopped = false;
	message = Message::None;
	for(const QVariant &change : changes)
	{
		const QVariantMap entry = change.toMap();
		chosen.insert(entry.value("setting").toString(), entry.value("value"));
	}
	return true;
}

bool StreamLifecycle::RestartWithSaved()
{
	if(restarting)
		return false;
	chosen.clear();
	return Restart();
}

void StreamLifecycle::Started()
{
	restarting = false;
	resuming = false;
	awake = false;
	stopped = false;
	message = Message::None;
}

void StreamLifecycle::Connected(QObject *settings)
{
	for(auto it = chosen.cbegin(); it != chosen.cend(); ++it)
		settings->setProperty(it.key().toLatin1().constData(), it.value());
	chosen.clear();
}

void StreamLifecycle::Stop()
{
	restarting = false;
	resuming = false;
	awake = false;
	stopped = true;
	chosen.clear();
}

StreamLifecycle::Close StreamLifecycle::CloseRequested(bool running, bool connected, OnClose setting)
{
	if(leaving)
		return running && !leaves_at_once ? Close::Stop : Close::Window;
	const bool was_restarting = std::exchange(restarting, false);
	if(!running)
	{
		Stop();
		return Close::Window;
	}
	// The stream is ending already, or never got going: there is nothing to ask about
	if(was_restarting || resuming || !connected || setting == OnClose::Stop)
	{
		Stop();
		return Close::Stop;
	}
	if(setting == OnClose::Ask)
		return Close::Ask;
	Stop();
	return Close::Rest;
}

void StreamLifecycle::Sleep(bool running)
{
	// What the player ended doesn't come back because the computer sleeps before it has ended
	if((!running || stopped) && !StreamsAgain())
		return;
	restarting = false;
	resuming = true;
	awake = false;
}

bool StreamLifecycle::Wake(bool running)
{
	if(!resuming)
		return false;
	return !std::exchange(awake, true) && !running;
}

void StreamLifecycle::Leave(bool at_once)
{
	Stop();
	leaving = true;
	leaves_at_once = at_once;
}

StreamLifecycle::Next StreamLifecycle::Ended(bool was_connected, bool failed, bool only_registered)
{
	last_connected = was_connected;
	registered = only_registered;
	if(leaving)
		return Next::Quit;
	if(restarting)
		return Next::Again;
	if(resuming)
		return awake ? Next::Resume : Next::Nothing;
	if(failed)
		message = Message::Failure;
	else
		chosen.clear();
	if(!quits_after_stream || failed || only_registered)
		return Next::Nothing;
	return message == Message::Notice ? Next::QuitAfterNotice : Next::Quit;
}

void StreamLifecycle::Failed()
{
	restarting = false;
	resuming = false;
	awake = false;
	message = Message::Failure;
}

bool StreamLifecycle::Dismiss()
{
	const bool quit = QuitPending();
	message = Message::None;
	chosen.clear();
	return quit && !StreamsAgain();
}

void StreamLifecycle::WithChosen(QObject *settings, const std::function<void()> &make) const
{
	QVariantMap saved;
	for(auto it = chosen.cbegin(); it != chosen.cend(); ++it)
	{
		const QByteArray name = it.key().toLatin1();
		saved.insert(it.key(), settings->property(name.constData()));
		settings->setProperty(name.constData(), it.value());
	}
	make();
	for(auto it = saved.cbegin(); it != saved.cend(); ++it)
		settings->setProperty(it.key().toLatin1().constData(), it.value());
}
