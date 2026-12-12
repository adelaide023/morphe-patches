<div align="center">

<picture><source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/banner-dark.svg"><img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/banner-light.svg" alt="Morphe patches" width="700"></picture>

[![Stars badge](https://img.shields.io/github/stars/adelaide023/morphe-patches?style=for-the-badge&label=Stars&color=E3B341&logo=github&logoColor=white)](https://github.com/adelaide023/morphe-patches/stargazers)

<a href="https://morphe.software/add-source?github=adelaide023/morphe-patches" title="Add this source to Morphe">
  <img alt="Add to Morphe" src="https://img.shields.io/badge/Morphe-Add%20this%20source-00A8FF?style=for-the-badge" height="32"/>
</a>

Candy Crush Saga patches: extra moves, boosters, unlimited lives, ad and tracking removal.

<!-- INDEX_START -->
<p align="center">
<a href="#-installing"><picture><source media="(min-width: 768px)" srcset=".github/readme/install.svg" width="298" height="79"><img src=".github/readme/install.svg" width="42%" alt="Install"></picture></a>&nbsp;<a href="#-patches-list"><picture><source media="(min-width: 768px)" srcset=".github/readme/patches.svg" width="298" height="79"><img src=".github/readme/patches.svg" width="42%" alt="Patches"></picture></a><br>
<a href="#-requests"><picture><source media="(min-width: 768px)" srcset=".github/readme/request.svg" width="298" height="79"><img src=".github/readme/request.svg" width="42%" alt="Request"></picture></a>&nbsp;<a href="#-building"><picture><source media="(min-width: 768px)" srcset=".github/readme/build.svg" width="298" height="79"><img src=".github/readme/build.svg" width="42%" alt="Build"></picture></a><br>
<a href="#-disclaimer"><picture><source media="(min-width: 768px)" srcset=".github/readme/disclaimer.svg" width="298" height="79"><img src=".github/readme/disclaimer.svg" width="42%" alt="Disclaimer"></picture></a>&nbsp;<a href="#-license"><picture><source media="(min-width: 768px)" srcset=".github/readme/license.svg" width="298" height="79"><img src=".github/readme/license.svg" width="42%" alt="License"></picture></a>
</p>
<!-- INDEX_END -->

</div>

## <img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/aqua/icons/patches.png" height="48" align="absmiddle" alt="Patches"> Patches list

<!-- PATCHES_START -->
> **[v1.3.2](https://github.com/adelaide023/morphe-patches/releases/tag/v1.3.2)**&nbsp;&nbsp;&middot;&nbsp;&nbsp;`main`&nbsp;&nbsp;&middot;&nbsp;&nbsp;**12 patches**&nbsp;&nbsp;&middot;&nbsp;&nbsp;[Full details](PATCHES.md)

### All apps

<details>
<summary>Tap to reveal all 1 apps</summary>

| # | App | Patches | Version | Package |
|---|---|---|---|---|
| 1 | <img src="https://publicmetadata.co.uk/com.king.candycrushsaga" width="24" height="24" align="top" alt=""> [**Candy Crush Saga**](PATCHES.md#candy-crush-saga-comkingcandycrushsaga) | 12 | `1.340.0.1`&nbsp;+2 | [`com.king.candycrushsaga`](https://play.google.com/store/apps/details?id=com.king.candycrushsaga) |

</details>

<!-- PATCHES_END -->

&nbsp;
## <img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/aqua/icons/installing.png" height="48" align="absmiddle" alt="Installing"> Installing

Click the button below, or manually add this repo URL to Morphe Manager: https://github.com/adelaide023/morphe-patches

<a href="https://morphe.software/add-source?github=adelaide023/morphe-patches">
  <img src=".github/assets/add-to-morphe.svg" alt="Add to Morphe" height="48">
</a>

Manager needs Android 8.0 or later. Turn on **Pre-release patches** for this source to get early builds.

&nbsp;
## <img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/aqua/icons/building.png" height="48" align="absmiddle" alt="Building"> Building

You need Java 21, the Android SDK (`ANDROID_HOME` or `sdk.dir` in `local.properties`) and a GitHub
token with `read:packages`:

```bash
./gradlew buildAndroid
```

The build writes the bundle to `patches/build/libs/`. See the
[Morphe documentation](https://github.com/MorpheApp/morphe-documentation) for setup instructions.

&nbsp;
## <img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/aqua/icons/requests.png" height="48" align="absmiddle" alt="Requests"> Requests

This source only contains Candy Crush Saga patches. If a Candy Crush Saga patch is not working, please open an issue.
## <img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/aqua/icons/disclaimer.png" height="48" align="absmiddle" alt="Disclaimer"> Disclaimer

These patches are provided as is, without warranty of any kind, for **educational and personal
use only**.

- **Use them only on apps you legally own.** They are for studying, accessibility tweaks and
  personal customization of software you already own or that is free. They are not a piracy
  tool: do not use them to obtain paid apps, subscriptions or content you have not licensed, and
  do not redistribute patched copies of anyone's apps
- **No apps are distributed here.** This repository holds patch source code and the scripts that
  build it. It hosts no APKs
- **Non-commercial project.** There are no paid tiers, no ads and nothing for sale. Do not sell
  these patches or patched apps, and be wary of anyone who does
- **Use at your own risk.** Modifying apps can violate their terms of service and may lead to
  account restrictions, bans, data loss or apps that no longer work. The authors accept no
  liability for any consequence of using these patches and give no guarantee that they work on
  any particular app or version
- **No affiliation.** This project is not affiliated with, endorsed by or connected to Google,
  Morphe, ReVanced or any app developer. All trademarks belong to their respective owners
- **Takedown requests.** If you are a rights holder and believe something here infringes your
  rights, open an issue naming the exact file or patch and describing the concern. It will be
  reviewed promptly and in good faith

&nbsp;
## <img src="https://raw.githubusercontent.com/adelaide023/morphe-patches/assets/aqua/icons/license.png" height="48" align="absmiddle" alt="License"> License

Morphe patches are licensed under the [GNU General Public License v3.0](LICENSE), with
additional conditions under GPLv3 Section 7 inherited from Morphe:

- **Attribution (7b):** all original notices and disclaimers are preserved.
- **Name & branding (7c & 7e):** the **"Morphe"** name, logos, and trademarks are not used to
  brand this project, which is a third-party bundle *for use with* Morphe.

See [NOTICE](NOTICE) for the full conditions.

Based on prior work by [ReVanced](https://github.com/ReVanced). Changes and their dates are
recorded in the Git history.

The Aqua pictures in the banner are fan and game art, credited in
[aqua/CREDITS.md](https://github.com/adelaide023/morphe-patches/blob/assets/aqua/CREDITS.md).
