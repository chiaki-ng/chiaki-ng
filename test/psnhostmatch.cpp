// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnhostmatch.h"

#include <cstdio>
#include <cstdlib>

int main()
{
    const QString duid(64, QLatin1Char('a'));
    const QString mac = QStringLiteral("020000000001");
    const QString registered = QStringLiteral("PS5-1234");
    const QString renamed = QStringLiteral("PS5-12534");
    const QByteArray verified = PsnHostMatch::fingerprint(duid, mac);

    using PsnHostMatch::Decision;
    struct TestCase {
        const char *description;
        QString duid;
        QString mac;
        QString remoteName;
        QString registeredName;
        int devices;
        int registrations;
        QByteArray binding;
        Decision expected;
    };

    const TestCase cases[] = {
        {"one character inserted without authorization", duid, mac, renamed, registered, 1, 1, {}, Decision::Ask},
        {"further rename of verified device", duid, mac, QStringLiteral("New name"), registered, 1, 1, verified, Decision::Match},
        {"same pair after restart", duid, mac, renamed, registered, 1, 1, verified, Decision::Match},
        {"different device", QString(64, QLatin1Char('b')), mac, renamed, registered, 1, 1, verified, Decision::Skip},
        {"different registration", duid, QStringLiteral("020000000002"), renamed, registered, 1, 1, verified, Decision::Skip},
        {"invalid stored binding", duid, mac, renamed, registered, 1, 1, QByteArray("invalid"), Decision::Skip},
        {"ambiguous PSN devices", duid, mac, renamed, registered, 2, 1, {}, Decision::Skip},
        {"ambiguous registrations", duid, mac, renamed, registered, 1, 2, {}, Decision::Skip},
        {"ambiguous even with binding", duid, mac, renamed, registered, 2, 1, verified, Decision::Skip},
        {"no PSN device", duid, mac, renamed, registered, 0, 1, {}, Decision::Skip},
        {"no registration", duid, mac, renamed, registered, 1, 0, {}, Decision::Skip},
        {"empty remote name", duid, mac, {}, registered, 1, 1, {}, Decision::Skip},
        {"blank remote name", duid, mac, QStringLiteral(" \t"), registered, 1, 1, verified, Decision::Skip},
        {"empty registered name", duid, mac, renamed, {}, 1, 1, {}, Decision::Skip},
        {"blank registered name", duid, mac, renamed, QStringLiteral(" "), 1, 1, {}, Decision::Skip},
        {"empty DUID", {}, mac, renamed, registered, 1, 1, {}, Decision::Skip},
        {"short DUID", duid.left(63), mac, renamed, registered, 1, 1, {}, Decision::Skip},
        {"long DUID", duid + QLatin1Char('0'), mac, renamed, registered, 1, 1, {}, Decision::Skip},
        {"invalid DUID", QString(64, QLatin1Char('g')), mac, renamed, registered, 1, 1, {}, Decision::Skip},
        {"empty MAC", duid, {}, renamed, registered, 1, 1, {}, Decision::Skip},
        {"zero MAC", duid, QStringLiteral("000000000000"), renamed, registered, 1, 1, {}, Decision::Skip},
        {"short MAC", duid, mac.left(11), renamed, registered, 1, 1, {}, Decision::Skip},
        {"long MAC", duid, mac + QLatin1Char('0'), renamed, registered, 1, 1, {}, Decision::Skip},
        {"invalid MAC", duid, QStringLiteral("02000000000x"), renamed, registered, 1, 1, {}, Decision::Skip},
    };

    int failures = 0;
    for (const auto &test : cases) {
        const auto decision = PsnHostMatch::checkRename(test.duid, test.mac, test.remoteName,
            test.registeredName, test.devices, test.registrations, test.binding);
        if (decision != test.expected) {
            std::fprintf(stderr, "Unexpected PSN rename decision for %s\n", test.description);
            ++failures;
        }
    }
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
