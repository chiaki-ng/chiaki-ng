// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_KEEPUNTIL_H
#define CHIAKI_KEEPUNTIL_H

#include <QObject>

#include <memory>

// Deletes an object nobody else needs once the last of its users is gone, or soon when it has none
template<typename Users>
void DeleteAfter(QObject *object, const Users &users)
{
	const std::shared_ptr<QObject> keep(object, [](QObject *object) { object->deleteLater(); });
	for(QObject *user : users)
		QObject::connect(user, &QObject::destroyed, user, [keep] {});
}

#endif // CHIAKI_KEEPUNTIL_H
