// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnfriends.h"

PsnFriends::PsnFriends(QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent)
	: QObject(parent),
	pause(std::move(pause)),
	call(this, pool)
{
}

void PsnFriends::SetService(std::shared_ptr<PsnService> service)
{
	if(!service && !this->service)
		return;
	this->service = std::move(service);
	call.Cancel();
	friends.clear();
	people.clear();
	shown.clear();
	pictures.clear();
	loaded = false;
	failure.clear();
	emit availableChanged();
	emit friendsChanged();
	emit loadingChanged();
}

void PsnFriends::RenewService(std::shared_ptr<PsnService> service)
{
	this->service = std::move(service);
	// The old one would still answer what is on its way
	if(call.IsRunning() || failure == NameOf(PsnTrouble::SignIn))
	{
		call.Cancel();
		load();
	}
}

void PsnFriends::loadPictures()
{
	if(OlderThan(PICTURES_MS) && !pause->IsOn())
		load();
}

void PsnFriends::loadFresh()
{
	if(OlderThan(FRESH_MS))
		load();
}

void PsnFriends::load()
{
	if(!service || call.IsRunning())
		return;
	failure.clear();
	call.Start([service = service](const auto &stop) { return service->Friends(stop); }, [this, asked = pause->Now()](auto answer) {
		if(!answer)
		{
			const auto trouble = PsnTroubleOf(answer.error());
			if(trouble == PsnTrouble::SlowDown)
				pause->SlowDown(asked);
			failure = NameOf(trouble);
			emit loadingChanged();
			return;
		}
		pause->Worked(asked);
		friends = std::move(*answer);
		loaded = true;
		loaded_at.start();
		shown.clear();
		pictures.clear();
		for(const auto &someone : friends)
		{
			const QString key = KeyOf(someone.account_id);
			Person &person = people[key];
			const QString name = PsnName(someone.online_id);
			const QString picture = SecureAddress(someone.avatar_url, true);
			// Without the name the rest is missing too, else a picture that is gone was removed
			if(!name.isEmpty() || !picture.isEmpty())
				person.picture = picture;
			if(!name.isEmpty())
				person.name = name;
			if(!person.picture.isEmpty())
				pictures.insert(key, person.picture);
			shown.append(QVariantMap{{"key", key}, {"name", person.name}, {"picture", person.picture},
				{"online", someone.online}, {"playing", PsnName(someone.playing)}});
		}
		emit friendsChanged();
		emit loadingChanged();
	});
	emit loadingChanged();
}
