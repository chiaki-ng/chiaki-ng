// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SIGNINRENEWAL_H
#define CHIAKI_SIGNINRENEWAL_H

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <functional>

// Renews the PlayStation sign-in for a stream that can't start without it. Only what was asked for last
// counts: once it is cancelled, or something else is asked for, an answer that still comes starts nothing.
class SignInRenewal : public QObject
{
	Q_OBJECT

	public:
		using Answer = std::function<void(bool renewed)>;
		// Asks PlayStation once and answers later; false when nobody is signed in
		using Ask = std::function<bool(const Answer &answer)>;
		static constexpr int RETRY_MS = 5000;
		static constexpr int TRIES = 6;

		explicit SignInRenewal(Ask ask, QObject *parent = nullptr, int retry_ms = RETRY_MS);
		void Once(std::function<void()> renewed, std::function<void()> failed);
		// For after sleep, when the internet takes a moment to be back
		void Patiently(std::function<void()> renewed, std::function<void()> failed);
		void Cancel();
		bool IsPending() const { return pending; }

	private:
		void Begin(std::function<void()> renewed, std::function<void()> failed, int tries);
		void Try();
		void End(bool success);

		Ask ask;
		std::function<void()> renewed;
		std::function<void()> failed;
		QTimer retry;
		QElapsedTimer asked;
		int retry_ms;
		int tries_left = 0;
		bool pending = false;
		quint64 generation = 0;
};

#endif // CHIAKI_SIGNINRENEWAL_H
