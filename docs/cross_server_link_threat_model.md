## Desktop cross-server v1 link threat model

### Scope and assumptions

This model covers a Teagram Desktop v1 link whose decoded host is not the
configured default: local link decoding, explicit consent, linked-account
enrollment, server-key confirmation, and Type 5 signup invites. Link contents
and the named host are attacker-controlled input. An attacker may send a
crafted link, operate the named host, or control its discovery response. A
compromised desktop, operating system, or client binary is outside this model.

Consent authorizes the client to contact the displayed host and begin
enrollment. Consent alone does not authenticate that server or establish that
it is trustworthy.

### Assets

- The destination account's username, password, MTProto authorization keys,
  session, contacts, peer data, and local caches.
- The per-account server selection and pinned RSA public key, which identify
  the endpoint allowed to receive that account's MTProto traffic.
- A Type 5 invite secret, which acts as a bearer credential for signup.
- The user's decision about which host a particular link may contact.

### Boundaries and controls

#### Link input and consent

The client parses and validates the v1 payload locally. For a non-default
host, it displays the decoded host as ASCII exactly as decoded and waits for
the user to confirm. Before that confirmation, it sends no discovery request,
key preflight, MTProto request, credential, account data, or invite secret to
the decoded destination. A later link or operating-system start URL cancels
the pending confirmation, so consent for one link cannot authorize another.
Canceling, invalidating, or replacing the pending link does not open its
destination.

After confirmation, the client can perform the selected server's discovery
flow. Public host discovery uses the platform TLS trust store; eligible local
selections use an anonymous key preflight. These requests identify the
client's network address and interest in the host, but carry no account
credentials or session data. The discovery and key-binding rules are detailed
in [server_enrollment.md](server_enrollment.md). No MTProto account request is
made until the discovered RSA key is pinned, and none is made using a key that
differs from a pin until the user confirms it.

#### Server identity and inherited pins

The RSA key used by MTProto is the server identity pin. A first pin is taken
from discovery without a fingerprint prompt: HTTPS authenticates public hosts,
and local or direct addresses are trusted on first use. When another account
already has a pin for the selected host, the client copies that pin into the
new, unenrolled account and records that its trust was inherited. It does not
copy MTProto authorization keys, a signed-in session, or account data. The
source account's pin remains unchanged.

If discovery presents a different key for an inherited pin, the new account
shows both the pinned and presented fingerprints and waits for confirmation
before using the presented key for MTProto. Confirming replaces the pin only
in that new account. An already-authorized account retains the existing
destructive identity-change confirmation and cleanup path; a changed server
cannot silently inherit that account's server-scoped identifiers.

If the server presents a different key again while that new account enrolls
after confirmation, the client asks once more before pinning it.

The user must verify a changed fingerprint through a trusted channel, such as
the fingerprint reported by the server operator. A confirmation click without
that check can enroll an attacker-controlled server.

#### Account, credential, and data isolation

When the destination differs from the originating account's server, a
confirmed link enrolls a separate account with its own account index, local
storage, server selection, pin, and future session. The source account remains
signed in. Peer and message identifiers are meaningful only on their
originating server, so an authorized account cannot be retargeted to another
server. A non-invite link for the exact server of the originating account may
open there after consent; it does not transfer that account to a different
host.

An account slot and a numeric user ID can both recur on another server, so
saved and recently closed windows also record the server identity (host, port,
and pinned key). They reopen only in a session on that server, which keeps
their peer IDs and access hashes from being sent anywhere else. Windows saved
without a server identity are not reopened on a pinned server.

Only after the endpoint and RSA pin are committed to the destination account,
and any changed-key prompt is accepted, does the username/password
flow send authentication requests through that account's MTProto connection.

The key a user accepts to replace a pin is stored on disk before the account
is wiped, together with the normalized host and port it was accepted for, and
kept until that server's new pin is committed. One record is kept for each
server: accepting or pinning a key for one leaves the others, and a record that
cannot be read is not written over, so no further replacement is accepted in
that slot. That account's slot is kept for as long as any record remains,
through startup and pruning; a lookup of the record that fails counts as
present. After a restart, a different presented key for that server prompts
again. A pin the slot still holds is compared only with a server of the same
normalized host and port.

A Type 5 secret is retained in the pending linked-signup flow after consent.
Before sending it, signup checks that the linked destination matches the
account's selected and pinned server. The invite is submitted through that
account's API connection, not through the source account or the default
server.

### Residual risks

- A malicious link can persuade a user to approve an attacker-controlled
  host. ASCII display avoids Unicode hostname substitutions, but does not
  prevent deceptive ASCII names or social engineering.
- First contact with a local or direct address can be impersonated, since
  nothing authenticates its key.
- Once the user confirms a host and supplies credentials, the
  destination server receives those credentials and the data the user sends
  to it. The client cannot make a server trustworthy by showing a prompt.
- After link consent, the destination can observe the client's network address
  and discovery traffic. This is an expected consequence of contacting it.
- A Type 5 secret can be used by whoever obtains it, subject to the destination
  server's signup rules. This flow limits its destination; it does not make the
  secret non-sensitive.

### Regression coverage

The standalone unit suite covers consent before opening a foreign host and
canceling consent when a newer link arrives in
`tests/unit/fragment_link_v1_tests.cpp`. It also covers Type 5 routing to the
confirmed host. Pin inheritance, the copied-pin mismatch confirmation, and
replacement without changing the source account's pin are covered in
`tests/unit/mtproto_dc_options_tests.cpp`,
`tests/unit/mtp_instance_tests.cpp`, and
`tests/unit/server_enrollment_tests.cpp`. The confirmation dialog wiring is
checked end to end by QA.
