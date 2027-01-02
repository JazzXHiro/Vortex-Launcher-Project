#pragma once

// The public half of the key releases are signed with: X then Y of an ECDSA
// P-256 point, in hex. scripts/new_update_key.ps1 writes it, once.
//
// Empty, the launcher never offers an update, and package_release.ps1 refuses
// to build a release that would carry one.
#define VORTEX_UPDATE_PUBLIC_KEY "6915840b2b2b484efbdeec15af64099bed8aa8a42b5ee5dfad3cf1b8411e5a131a378b2d21ef3c8ffb5b538073c6258ed6f077c2f5814136ca40521b3a04f6c9"
