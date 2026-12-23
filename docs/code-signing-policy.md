# Code Signing Policy

!!! Info "Status"

    chiaki-ng has applied to SignPath Foundation. Until the application is accepted, the Windows releases are not signed.

Free code signing provided by [SignPath.io](https://about.signpath.io/){target="_blank" rel="noopener"}, certificate by [SignPath Foundation](https://signpath.org/){target="_blank" rel="noopener"}.

Starting with chiaki-ng 2.0, the Windows releases of chiaki-ng, both the portable zip and the installer, are signed. Windows shows **SignPath Foundation** as their publisher.

## What Is Signed

- Only releases built from this repository's source code, by its GitHub Actions release workflow on GitHub's own machines, are signed.
- Each release is signed only after one of the approvers below approves it in SignPath.
- Weekly test builds and builds from forks or pull requests are not signed.

## Team

- Committers and reviewers: [Maintainers](https://github.com/orgs/chiaki-ng/teams/maintainers){target="_blank" rel="noopener"}
- Approvers: [Owners](https://github.com/orgs/chiaki-ng/people?query=role%3Aowner){target="_blank" rel="noopener"}

Every change from someone who is not a committer, such as a pull request, is reviewed by a maintainer before it is merged.

## Privacy

chiaki-ng's developers don't collect any of your data. What the app sends, and to whom, is in the [Privacy Policy](privacy.md).
