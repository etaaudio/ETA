# Copyright 2026 etaaudio
# Distributed under the terms of the MIT license
# ETA receiver for Gentoo and Gentoo-based systems (GentooPlayer), OpenRC or systemd.

EAPI=8

inherit systemd toolchain-funcs

DESCRIPTION="ETA (aEther Transport Audio) receiver: bit-perfect audio from an ETA sender to a DAC"
HOMEPAGE="https://github.com/etaaudio/ETA"
SRC_URI="https://github.com/etaaudio/ETA/releases/download/v${PV}/ETA-${PV}-source.tar.gz -> ${P}.tar.gz"
S="${WORKDIR}/ETA-${PV}"

LICENSE="MIT"
SLOT="0"
KEYWORDS="~amd64 ~arm64"
IUSE="+dnssd"

DEPEND="media-libs/alsa-lib"
RDEPEND="${DEPEND}
	dnssd? ( net-dns/avahi[mdnsresponder-compat] )
	sys-apps/shadow
"

src_compile() {
	# eta-tui is Rust and needs vendored crates: install it from the release tarball if wanted
	emake -C linux CC="$(tc-getCC)" CFLAGS="${CFLAGS}" WERROR= eta-rx/eta-rx eta-hwstamp
}

src_install() {
	dobin eta-receiver/linux/eta-rx/eta-rx eta-receiver/linux/eta-setup
	exeinto /usr/lib/eta
	doexe eta-receiver/linux/eta-tune eta-receiver/linux/eta-hwstamp eta-receiver/linux/migrate.sh eta-receiver/linux/first-config.sh
	insinto /usr/share/eta
	doins eta-receiver/linux/eta-rx/eta-rx.conf
	doins eta-receiver/linux/measured-boards
	newinitd eta-receiver/linux/eta-rx/eta-rx.openrc eta-rx
	systemd_dounit eta-receiver/linux/eta-rx/eta-rx.service
	dodoc README.md docs/INSTALL.md
}

pkg_postinst() {
	sh /usr/lib/eta/migrate.sh || die
	sh /usr/lib/eta/first-config.sh || die
	elog "Choose the port and DAC, start it and check it:  eta-setup  (eta-setup check: what is wrong)"
	elog "Or start the receiver by hand:"
	elog "  OpenRC:  rc-update add eta-rx default && rc-service eta-rx start"
	elog "  systemd: systemctl enable --now eta-rx"
	elog "Watch it without root: usermod -aG eta <you>, log in again, then eta-tui (from the release tarball)."
}
