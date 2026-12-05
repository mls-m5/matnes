# Contributing to matnes

Thank you for helping! Before your first pull request can be merged:

1. **Sign the Contributor License Agreement** ([CLA.md](CLA.md)). You keep the
   copyright in your contributions; you give the maintainer a permanent
   license to use them and to license matnes under any terms, including
   commercial licenses. This keeps the project able to stay free for
   noncommercial use while companies pay for commercial licenses
   ([LICENSE](LICENSE)). The CLA Assistant bot comments on your first pull
   request with a link; signing takes one click with your GitHub account and
   covers all your later pull requests. Pull requests cannot be merged
   without it.
2. **Only submit your own work.** Code, art or sound from elsewhere needs its
   source and license stated (CLA section 7). Never add game ROMs or other
   copyrighted game data, not even for tests.
3. **Keep CTest green** (`ctest --test-dir build --output-on-failure`) and
   write code, comments, docs and commit messages in English.

## For the maintainer: turning on CLA Assistant

1. Put the text of `CLA.md` in a GitHub gist (CLA Assistant reads the
   agreement from a gist).
2. Sign in at <https://cla-assistant.io> with GitHub, choose this repository
   and link the gist.
3. In the repository settings, add a branch protection rule for `master`
   that requires the `license/cla` status check, so nothing is merged without
   a signature.
4. When `CLA.md` changes, update the gist; CLA Assistant asks contributors to
   sign the new version.
