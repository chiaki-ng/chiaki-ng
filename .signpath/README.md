# Signing the Windows releases

The Windows releases are signed as the Mac ones are: in `.github/workflows/build-release.yaml` each
Windows build job hands its files on unsigned, and a signing job in the `release` environment, which
only serves `v*` tags, signs them, builds the zip and installer, and uploads them. It signs through
[SignPath Foundation](https://signpath.org/). See the
[Code signing policy](https://chiaki-ng.github.io/chiaki-ng/code-signing-policy/).

Signing is off until the repository has:

- `SIGNPATH_ORGANIZATION_ID`, a variable or a secret of the `release` environment, which turns the signing steps on
- the secret `SIGNPATH_API_TOKEN` in the `release` environment, for a SignPath user that may submit
  signing requests
- optionally `SIGNPATH_SIGNING_POLICY`, a variable or a secret of the environment: the signing policy to use; without it the jobs use
  `release-signing`. Set it to the test policy while SignPath's self-signed test certificate is in use,
  then remove it once the production certificate is imported

The SignPath project `chiaki-ng` has the signing policy `release-signing` and the artifact
configurations `app-files` and `installer`, whose copies are in `artifact-configurations/`.

Each Windows signing job sends two signing requests, the program files and then the installer, and each
waits up to two and a half hours for a maintainer to approve it in SignPath.
