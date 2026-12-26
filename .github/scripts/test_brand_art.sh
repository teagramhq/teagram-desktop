#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
telegram_dir="${repo_root}/Telegram"

# SHA-256 of each Teagram brand file. A mismatch means the file is Telegram's
# original again, a default place carries another mark, or the art was changed
# without updating this list. The one-colour files are the design's, byte for
# byte; the only mugs listed are artwork of the icon picker.
brand_hashes=(
  "Resources/art/logo_256.png 74b0b04c02fe52cd59bdfda9f89992a605a56c3ba3e5db83e011156c937fc3d4"
  "Resources/art/logo_256_no_margin.png 9e943257c7e931782ca742e6a4a4e3fbb5ebf946bfa145f6450e7f727486fb4e"
  "Resources/art/icon16.png 173a125fa23752e161b272db0b30e1fa838280e84d16b4c873dc6011364d45ac"
  "Resources/art/icon16@2x.png 5f5a5c43b6de696358409423991c6fc840a0fb7883de537bf416a75186227ad1"
  "Resources/art/icon32.png e28a8172b2994ce6a10e6fa996ff7517742e887bf289243e5de2f4c46779f003"
  "Resources/art/icon32@2x.png 4c7cce34f43706e619e7e28830057eb0b74961f2be6b84f9740f3e11b03d4176"
  "Resources/art/icon48.png 333f35b2df9d8ad8ad5d89ef953820b0d190d1f7e145447df132a5e9e21bf9e5"
  "Resources/art/icon48@2x.png f080a20ea0ae354e2faae18fdf415879724d95d17dac135dcde14e6565a0438c"
  "Resources/art/icon64.png dbc30051f509d5afa1b4d4ed6b5ace2eacae86de5ea850cd848b37185dd784c5"
  "Resources/art/icon64@2x.png 5d2702434680fede011d5c4b27fc0e6cf864c95ef647f1237d6cd153ba3bf6dc"
  "Resources/art/icon128.png 488701f5410639b3321a5d5b528db5fe1278f76819ca441f2474486cfc2c6d65"
  "Resources/art/icon128@2x.png b2f4a48f895c65761805d855f7da3e59d638c63bd7f3d0d7b32f6c3d5e4e32da"
  "Resources/art/icon256.png 74b0b04c02fe52cd59bdfda9f89992a605a56c3ba3e5db83e011156c937fc3d4"
  "Resources/art/icon256@2x.png 8c12f5d772eb59f6f796a92c2ec6f116f2761f529c7074fc6c01eecbd7996abb"
  "Resources/art/icon512.png 668ba90e9cc1eb4661b682c916ea920962ff8503c3c5b6d700fc0ab0a3de1026"
  "Resources/art/icon512@2x.png 46f2956873301be469de79c29d682c64baa70c5e13e68bf2e47067bb7f646c43"
  "Resources/art/icon_green.png f8774a9beef87871e0c9fc4e75bb70188ecc8f3242816cbaded58d882a75280e"
  "Resources/art/iconbig_green.png 9e943257c7e931782ca742e6a4a4e3fbb5ebf946bfa145f6450e7f727486fb4e"
  "Resources/art/icon256.ico b32945789feae8dc10a402b3bf5ca9b4f5ecb08c952863d716eb84a3ebe1a443"
  "Resources/art/icon_round512@2x.png e261b9641afb73f49fc2b2b0672f553562722acde93ccef1fde2b747e0c80b72"
  "Resources/art/teagram-icon.svg 80067d7f6ce4d3d08f4859dda98a97c1fdaddb045c375ba37fca5b411630d729"
  "Resources/art/teagram-icon-16.png 0b481c8e0c78fd5e0bfac7fb54a8a9a1772c3c9dfeac1e09f3677fb57f5b18aa"
  "Resources/art/teagram-icon-32.png d06527fdc0b1fbcc68b69416057d47d4b802b585b2d9deb8203f9e6454828c60"
  "Resources/art/teagram-icon-64.png 2acbbe8b5d846b58b11c13644aab633cd8389e5b792d1f726d28bd5f456e6e54"
  "Resources/art/teagram-icon-128.png ebd24e4ec2addd5677a1d66443ba905cfd40e04160d2b0665f45b497076d9522"
  "Resources/art/teagram-icon-256.png 8d3b40730fa2dae63ae2f16ea0e1f05b45650cb24094fc6bcded61f0ea9466e8"
  "Resources/art/teagram-icon-512.png 150a1332053249bb1418a3d8e51c74bf7eb8ba9656429da199771337ed1c86d5"
  "Resources/art/teagram-icon-1024.png e261b9641afb73f49fc2b2b0672f553562722acde93ccef1fde2b747e0c80b72"
  "Telegram/Images.xcassets/Icon.iconset/icon_128x128.png ebd24e4ec2addd5677a1d66443ba905cfd40e04160d2b0665f45b497076d9522"
  "Telegram/Images.xcassets/Icon.iconset/icon_128x128@2x.png 8d3b40730fa2dae63ae2f16ea0e1f05b45650cb24094fc6bcded61f0ea9466e8"
  "Telegram/Images.xcassets/Icon.iconset/icon_16x16.png 0b481c8e0c78fd5e0bfac7fb54a8a9a1772c3c9dfeac1e09f3677fb57f5b18aa"
  "Telegram/Images.xcassets/Icon.iconset/icon_16x16@2x.png d06527fdc0b1fbcc68b69416057d47d4b802b585b2d9deb8203f9e6454828c60"
  "Telegram/Images.xcassets/Icon.iconset/icon_256x256.png 8d3b40730fa2dae63ae2f16ea0e1f05b45650cb24094fc6bcded61f0ea9466e8"
  "Telegram/Images.xcassets/Icon.iconset/icon_256x256@2x.png 150a1332053249bb1418a3d8e51c74bf7eb8ba9656429da199771337ed1c86d5"
  "Telegram/Images.xcassets/Icon.iconset/icon_32x32.png d06527fdc0b1fbcc68b69416057d47d4b802b585b2d9deb8203f9e6454828c60"
  "Telegram/Images.xcassets/Icon.iconset/icon_32x32@2x.png 2acbbe8b5d846b58b11c13644aab633cd8389e5b792d1f726d28bd5f456e6e54"
  "Telegram/Images.xcassets/Icon.iconset/icon_512x512.png 150a1332053249bb1418a3d8e51c74bf7eb8ba9656429da199771337ed1c86d5"
  "Telegram/Images.xcassets/Icon.iconset/icon_512x512@2x.png e261b9641afb73f49fc2b2b0672f553562722acde93ccef1fde2b747e0c80b72"
  "Telegram/Images.xcassets/Icon.appiconset/icon128.png ebd24e4ec2addd5677a1d66443ba905cfd40e04160d2b0665f45b497076d9522"
  "Telegram/Images.xcassets/Icon.appiconset/icon128@2x.png 8d3b40730fa2dae63ae2f16ea0e1f05b45650cb24094fc6bcded61f0ea9466e8"
  "Telegram/Images.xcassets/Icon.appiconset/icon16.png 0b481c8e0c78fd5e0bfac7fb54a8a9a1772c3c9dfeac1e09f3677fb57f5b18aa"
  "Telegram/Images.xcassets/Icon.appiconset/icon16@2x.png d06527fdc0b1fbcc68b69416057d47d4b802b585b2d9deb8203f9e6454828c60"
  "Telegram/Images.xcassets/Icon.appiconset/icon256.png 8d3b40730fa2dae63ae2f16ea0e1f05b45650cb24094fc6bcded61f0ea9466e8"
  "Telegram/Images.xcassets/Icon.appiconset/icon256@2x.png 150a1332053249bb1418a3d8e51c74bf7eb8ba9656429da199771337ed1c86d5"
  "Telegram/Images.xcassets/Icon.appiconset/icon32.png d06527fdc0b1fbcc68b69416057d47d4b802b585b2d9deb8203f9e6454828c60"
  "Telegram/Images.xcassets/Icon.appiconset/icon32@2x.png 2acbbe8b5d846b58b11c13644aab633cd8389e5b792d1f726d28bd5f456e6e54"
  "Telegram/Images.xcassets/Icon.appiconset/icon512.png 150a1332053249bb1418a3d8e51c74bf7eb8ba9656429da199771337ed1c86d5"
  "Telegram/Images.xcassets/Icon.appiconset/icon512@2x.png e261b9641afb73f49fc2b2b0672f553562722acde93ccef1fde2b747e0c80b72"
  "Resources/art/teagram-app-icon-mug-signal.svg b42c446dd88091710621bb936e2b31ea44b2cea2344b47df0ac37a4855acb16e"
  "Resources/art/teagram-app-icon-mug-tea.svg c0a4bbca7fcf5e2aefe34de9d1f9388c4aadcfe7e8a532d3a92fac74affb2ff8"
  "Resources/art/teagram-app-icon-mug-green.svg eacc5cb346476ced0d63162be9113140e8bd3dc2d5d03814c931c54240d0866c"
  "Resources/art/teagram-app-icon-mug-sky.svg 0206370ec8ac4ce7f1eacab57477f4c71f02bbd760c24e35bf9cf2f78b6ca0d3"
  "Resources/icons/mac_tray_icon.png 518b58b3f21cf5dddf6ddb0fe6280b966526f7256b8cc72b749fb00eae03b12a"
  "Resources/icons/mac_tray_icon@2x.png 11041e55b1ff7b455d1e874ea5f46a14a33ea429d7060e7bf414db0ea125c952"
  "Resources/icons/mac_tray_icon@3x.png 3c0c2d621b06951f426d1fb277e5486b1e4900925d96a04b444c0dea9b962f8f"
  "Resources/icons/tray_monochrome.svg 7227efae37836bf0ec8b64269bc01c479d17d98bf8ae7015eda3c3489a7ed815"
  "Resources/icons/tray_monochrome_attention.svg 9a3204beb6702c5086adb3b6eaca5f70272b418c668e2f38ff789968c9038f40"
  "Resources/icons/tray_monochrome_mute.svg d689e4d1c00b40f530da014a5643cadf6103b3bf84645cc8f06b7301b6b7bc6f"
  "Resources/icons/plane_white.svg e3fd0604812a21d70aac83beb18edcf25c6db5ea55a17b2b8ed7b6a69edde693"
  "Resources/icons/intro_qr_plane.png 36c59cd4392bb07752374095442bdfe6c2003efe8e7be57b55ae498c3bbe5dbf"
  "Resources/icons/intro_qr_plane@2x.png 8c7d69ba50d0764e2e6ba1f467250cb22e7f82104ca5a7e14b8a3d272157c9d4"
  "Resources/icons/intro_qr_plane@3x.png 14628f8871192c4644b6461f4cc583ff2733a0ff2065254ef34ece0873b139f9"
  "Resources/icons/intro_plane_top.png 7fe9cdd79c7eca6f7237f03f4d75710da505006be00071cfad0611ff374a0822"
  "Resources/icons/intro_plane_top@2x.png daaf2eb55c70cea4bca67bd43e301b285a7e0eeb5bc229581b465b36ed1cb85a"
  "Resources/icons/intro_plane_top@3x.png 5ff55e612b0c866f7ea51f8cf19535b20f95725ac22018ed89d62ca2de0c14fb"
)

failed=0
for entry in "${brand_hashes[@]}"; do
  name="${entry% *}"
  expected="${entry##* }"
  path="${telegram_dir}/${name}"
  if [[ ! -f "${path}" ]]; then
    printf 'Missing brand art: Telegram/%s\n' "${name}" >&2
    failed=1
    continue
  fi
  actual="$(sha256sum "${path}" | cut -d ' ' -f 1)"
  if [[ "${actual}" != "${expected}" ]]; then
    printf 'Telegram/%s is not the Teagram brand art.\n' "${name}" >&2
    failed=1
  fi
done

# The intro cover is one layer; the paper plane's other layers stay removed.
intro_style="${telegram_dir}/SourceFiles/intro/intro.style"
for layer in intro_plane_inner intro_plane_outer intro_plane_trace; do
  if compgen -G "${telegram_dir}/Resources/icons/${layer}*" >/dev/null \
    || grep -q "\"${layer}\"" "${intro_style}"; then
    printf 'Removed intro layer is back: %s\n' "${layer}" >&2
    failed=1
  fi
done

if [[ "${failed}" != 0 ]]; then
  exit 1
fi

printf 'Brand art tests passed.\n'
