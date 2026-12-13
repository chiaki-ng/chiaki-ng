#pragma once

#include <QStringList>
#include <QVariantList>

// Adds an "accounts" list to each discovered host row: every settings profile
// that holds a registration for that console, read without switching profile.
void AddConsoleAccounts(QVariantList &rows, const QStringList &profiles, const QString &current_profile, const QString &default_name);

int ConsoleRowIndex(const QVariantList &rows, const QString &mac);
