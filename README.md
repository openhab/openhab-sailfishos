<!-- markdownlint-disable MD041 -->
<p align="center">
    <a href="https://github.com/openhab/openhab-sailfishos/actions/workflows/build.yaml"><img alt="GitHub Action" src="https://github.com/openhab/openhab-sailfishos/actions/workflows/build.yaml/badge.svg"></a>
    <a href="https://crowdin.com/project/openhab-sailfishos"><img alt="Crowdin" src="https://badges.crowdin.net/openhab-sailfishos/localized.svg"></a>
    <br>
    <img alt="Logo" src="icons/harbour-openhab.svg" width="100">
    <br>
    <b>openHAB client for Sailfish OS</b>
</p>

## Introduction

This app is a native client for openHAB which allows easy access to your sitemaps.
The documentation is available at [www.openhab.org/docs/](https://www.openhab.org/docs/).

<p align="center">
<a href="https://github.com/openhab/openhab-sailfishos/releases"><img src="docs/images/get-it-on-logos/get-it-on-jollaStore.png" alt="Get it on the Jolla Store" height="55"></a>
<a href="https://openrepos.net/content/openhabfoundationev/openhab-smart-home-automation"><img src="docs/images/get-it-on-logos/get-it-on-openrepos.png" alt="Get it on OpenRepos" height="55"></a>
<!--<a href="https://sailfishos-chum.github.io/apps/harbour-openhab/"><img src="docs/images/get-it-on-logos/get-it-on-chum.png" alt="Get it on CHUM" height="55"></a>-->
<a href="https://github.com/openhab/openhab-sailfishos/releases"><img src="docs/images/get-it-on-logos/direct-rpm-download.png" alt="Direct RPM Download" height="55"></a>
</p>

### Add to Harpoon

[Harpoon](https://github.com/JuhaniLehtimaeki/Harpoon) installs Sailfish OS apps straight from their repository and keeps them up to date. In Harpoon, pull down, choose **Add app** and then **Scan QR code**:

<p align="center">
<a href="https://github.com/JuhaniLehtimaeki/Harpoon"><img src="docs/images/add-to-harpoon.png" alt="QR code: https://github.com/openhab/openhab-sailfishos" width="200"></a>
</p>

The code contains the repository address, `https://github.com/openhab/openhab-sailfishos` - you can also type or paste it into **Add app**.

## Features

- Demo Mode: Explore the app without connecting to an openHAB server
- Local authentication supported - if enabled on openHAB server.
- Display your Main UI Webview
- Display your sitemaps and widgets and control your devices from your mobile device
- Supported widgets/element-types within sitemap: Frame, Text, Group, Switch, Switches with Button-Mappings, Selections, Slider, Rollershutter, Colorpicker, Setpoint, Image, Mapview, Input, Webview, Video, Colortemperaturepicker, Buttongrid, Chart
- Confirmation dialog before a command is sent, if the sitemap element asks for it (`confirmCmd`, openHAB 5.3 or later)
- Customizable CoverAction-Buttons (incl. selectable icons) via Settings
- Customizable CoverPage (display of max. 2 item states) via Settings
- Notifications when a CoverAction or NFC command fails
- Remote access via openHAB Cloud (myopenhab.org or self-hosted): the app uses the local server when it is reachable and switches to the remote server otherwise
- Notifications from openHAB rules (`sendNotification`, `sendBroadcastNotification`) via openHAB Cloud while the app is running, with a notification history and opening the notification's target on tap
- NFC Tag support: Write item commands or sitemap pages to NFC tags and trigger them by laying the tag on your phone - compatible with tags written by the openHAB Android app (NFC Forum Type 2 tags like NTAG21x; Type 5 tags like ICODE SLIX are not supported by Sailfish OS)

<img src="docs/images/main-ui.png" alt="Main UI" width=200px> <img src="docs/images/sitemap-1.png" alt="sitemap view" width=200px> <img src="docs/images/sitemap-2.png" alt="Sitemap view" width=200px>

For more screenshots, see [docs/images/](docs/images/) in the GitHub repository.

## Technical Information

- QT-Version 5.6.3
- Tested on Sailfish OS 5.0.0.62

## Roadmap

- Notifications while the app is closed and real push via UnifiedPush (openHAB add-on)
- Add support for openHAB tiles (HABPanel, Basic UI, etc.)
- Show Item History (context menu on item in sitemap)

## Contributing to the project

We are happy about any contribution to the project, whether it's bug fixes, new features, translations or documentation.

Please check out our [Developer Guide](docs/DEV-GUIDE.md) for more information on how to contribute.

## Localization

Concerning all [translations/*](translations/) files in the GitHub repository:

All language/regional translations are managed with [Crowdin](https://crowdin.com).
Please do NOT contribute translations as pull requests against the [translations/*](translations/) files directly, but submit them through the Crowdin web service:

- [https://crowdin.com/project/openhab-sailfishos](https://crowdin.com/project/openhab-sailfishos)

Thanks for your consideration and contribution!

## Trademark Disclaimer

Product names, logos, brands and other trademarks referred to within the openHAB website are the property of their respective trademark holders. These trademark holders are not affiliated with openHAB or our website. They do not sponsor or endorse our materials.

Sailfish OS and the Sailfish OS logo are trademarks of Jolla Group Ltd.
