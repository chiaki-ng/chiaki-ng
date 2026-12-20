# How PlayStation accounts are saved

A settings profile holds any number of PlayStation accounts, one of which is in use. The code is in
`gui/include/savedaccounts.h`, its tests in `test/savedaccounts_test.cpp`.

## What a profile held before

One sign-in, in keys of its own (`settings/psn_*`):

| Key | Holds |
| --- | --- |
| `psn_account_id` | the account, Base64 |
| `psn_online_id` | its name |
| `psn_auth_token`, `psn_auth_token_expiry`, `psn_refresh_token` | Remote Play access |
| `psn_app_account`, `psn_app_token`, `psn_app_token_expiry`, `psn_app_refresh_token` | access to PSN's pages, with the account it belongs to |
| `psn_device_id` | names this computer to PSN |

and one row for each console in `registered_hosts`, with the keys of one pairing and the account they belong to
(`account_id`, 0 on rows older than that field, which are taken to be the profile's account).

The released version (branch main) writes only `psn_account_id`, `psn_auth_token`,
`psn_auth_token_expiry` and `psn_refresh_token`, and of a console its names, keys and PIN. It leaves the other keys as
they were, also when somebody else signs in, and writes consoles by their place in the list, so `account_id` can end up
on another console's row.

## What it holds now

Those keys stay exactly as they are and mean the account in use. Everything else is beside them, in the same file:

| Key under `settings/` | Holds |
| --- | --- |
| `psn_accounts/<id>` | the other accounts, each with the same values as above |
| `psn_accounts/in_use` | whose the keys of the account in use are, while there are others or `account_hosts` |
| `account_hosts/<console>-<id>` | every pairing in one value, with its keys and whose it is |
| `account_hosts/writing` | there while these count, and `true` while the rows don't, as they are being written |
| `psn_account_info/<id>` | of any account: `added` (its place in the list), `picture` (address), `kind`, and `own_name`, which somebody gave it here as its online ID isn't known |

They are under `settings/` because every version removes that group when a profile is deleted.

`kind` is `id` for an account added by its ID alone, which never signs in, and `expired` for one whose sign-in
PlayStation no longer takes. `registered_hosts` has one row for each console: the pairing of the account in use
where it has one, or else another's.

Somebody with one account and only their own consoles has nothing of this but the picture's address. A console that
was registered for somebody who isn't in use, such as an account that signed out, brings `account_hosts` and `in_use`,
but only once this version saves something. A start alone changes nothing in the file of one account, unless the
released version signed it out or signed in somebody else: then the name, the device and the access to PSN's pages that
it left behind are removed.

## Reading an old file

There is nothing to convert. The sign-in there is the account in use, and no other is held.
When a second account comes, rows with no account are given to the one in use so far, which is what they were
taken to be all along.

A sign-in without a valid ID, which the released version can have saved, is used and renewed as it was there and can be
signed out, but isn't in the list of accounts.

## Switching

On systems where each value is written by itself (the Windows registry), the app can be stopped halfway, so the order is:

1. the account in use is written beside, its refresh token last, which is what makes it an account;
2. `psn_refresh_token`, `psn_auth_token` and then `psn_account_id` are emptied, so that no token is ever there without
   an account. The name, the device and the app tokens of the account before go next, and only then the new ones are
   written, with the ID before the tokens and the refresh token last. `psn_accounts/in_use` says the account before
   until its values are gone and the new one from then on, so that nobody gets them when a released version signs in
   somebody in between;
3. the account now in use is removed from beside, its refresh token first.

A start in between finds an account twice, or none in use, or one half written, and puts that right. No token is ever
read together with another account's ID.

What a released version registered or deleted is only in the rows, so that goes to `account_hosts` before `writing` is
set. Pairings go to `account_hosts` first, each whole or not at all. While `writing` is `true`, they count and the rows
don't. Without `writing`, the rows alone count. Rows are written over those that are there and the ones too many are
removed last, so that no console is missing in between, also with one account.

Every version takes the last row that has a console's address. When consoles move up a row, because one was deleted, the
new address is written first: the row is then ignored until it is whole, as the next one still has that console. When
they move down, because one was added, the address is written last: until then the row is still ignored for the console
it had, which is whole in the row after it. A save that deletes and adds does the one and then the other.

Registering a console again for the same account writes over its key in place. Stopped in between, half of each key is
left, and the console has to be registered once more.

While a released version writes the rows, `registered_hosts/size` is gone. Rows without it were not finished, so then too
only `account_hosts` counts, and consoles come back if somebody takes all rows out of the file by hand. A size of zero means
that every console was deleted. With one account there is no `account_hosts`, and consoles whose rows a released version
didn't finish are gone, as they always were.

What a released version registers after this one was stopped in the middle of writing has to be registered again, as the
rows don't count then.

A released version moves consoles to other rows and leaves `device_uid` and `last_address` behind. `device_of` beside them
is the address of the console they belong to, and they are ignored for any other. Rows without it are read as they are.
While a row gets another console, `device_of` is `-`, so a stop in between leaves the two ignored.

A stream that is started by the command line, a shortcut, a link or at launch takes the account its console is paired
for into use until the app is closed, and writes nothing. Only a choice made in the app is saved.

## Several copies of the app

Before accounts or pairings change, a copy takes a lock file beside the settings (in the temporary folder where they
aren't a file) and reads them again, and it writes them before it lets go. It waits for the lock for a second at most
and then goes on without it, and doesn't wait again before it had the lock once. A copy that hung and goes on later can
write over what others saved meanwhile.

A copy keeps the account it uses when another one chooses a different one. When it was signed out there, the copy goes
on with the one that the file has in use by then, and keeps that.

What a copy saves about something it knew before is compared with the file under the lock: a refused refresh token only
ends the sign-in that still has it, and a sighting of a console is only saved when the console is still there with the
same key.

The released version knows nothing of the lock. It and this version shouldn't be open at the same time, as each can
write over what the other one saved.

## Going back to the released version

It reads the keys it knows: the account in use is signed in, every console is there and plays at home. The other
accounts wait, unseen. What it changes is taken over on the next start of this version, and saved
there before anything else, so that it holds for the starts after that too:

| The released version | Then |
| --- | --- |
| renews the sign-in | it is in the keys of the account in use |
| signs out | that account is gone, and the first of the others is in use |
| signs in with an account that waits beside | its new sign-in counts, with its name, device and access to PSN's pages from beside; the one that was in use is gone |
| signs in with another | that one is in use, without a name until it is known, and the one it replaced is gone |
| deletes a console | its other pairings go too |
| registers a console, new or again | the new pairing is that of the account it had in use, and the others stay |
| deletes the profile | every account and pairing of it goes |
| imports a file | everything in the profile is replaced, the other accounts too |

Whose pairing a row is, is found by the console and its keys, not by `account_id`. A row whose keys aren't known is
that of the account in `psn_account_id`, or of the one in `psn_accounts/in_use` when it signed out since.

With one account `psn_app_account` tells that somebody else signed in. Where the one before had no access to PSN's
pages, nothing tells it, and the name can be the last one's until the new one is known.

Its export copies every key of the file, so one made there by someone with several accounts has their sign-ins too.
Import here leaves those out.

## Export and import

An export has what it had before: settings, consoles with their keys, and the Remote Play access of the account
in use, which is the one that is seen in the copy of the app that exports. It has nothing of the other accounts' sign-ins, and no access to PSN's pages. The consoles' other
pairings are in it, as the consoles' keys always were.

Import replaces the settings, the consoles and the account in use. The other accounts of the profile stay, as they
aren't in the file. Where there are some, the account that was in use joins them instead of being replaced, and an
account of the file that is held here keeps its sign-in from here, which is the newer one. With a single account it
is as before: what the file has counts.

## Who writes a sign-in

Two write one: the app, which renews the Remote Play access, and the core, which renews that and the access to PSN's
pages for what it asks PlayStation.

- The app's renewal names its account and the refresh token it was asked with. The answer is written where that account
  is by then, in use or beside, and only if its refresh token is still the same one. The app never asks twice at once
  for one account. When it is refused and another copy has saved a newer refresh token, it asks again with that one.
- The core saves whole accounts. Of these only the parts that it changed itself are taken over, and a part that somebody
  else renewed meanwhile is kept, unless the core has a new refresh token too.
- Neither brings back an account that was signed out. A new one is taken only from the sign-in that is running, and
  not once that was cancelled.
