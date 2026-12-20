# Install an owner-signed app

Aster can run native SDK apps from a read-only disk. Build the boot images once with your **public** key. After that, select a different app disk at startup to install an update or roll back. Standard Workshop builds have no owner key and will reject the disk.

Run the examples from the source root on Linux with the [Workshop dependencies](../README.md#build-and-boot) and OpenSSL 3. Use trusted source code and tools. The compiler and signing tool run on your host. Keep the private key outside the source tree, guest disks and release artifacts.

## Enroll a key and build two examples

Use a new local folder for this exercise. Save the private key securely if you plan to issue updates.

```sh
d="$HOME/aster-owner"
mkdir -m 700 "$d"
python3 tools/apps.py keygen "$d/owner.key" "$d/owner.pub"
bash tools/workshop.sh core --owner "$d/owner.pub"
```

This writes a separate `media/workshop-core-owner` profile with both BIOS and UEFI images. You can also use `studio` or `developer`. Rebuilding that owner profile with a different public key changes which signer the images accept.

Inspect the [Words manifest](../sdk/programs/words.json) and [source](../sdk/programs/words.c). The first command shows the requested permission, executable size and hash. Each `--build` invocation compiles the specified source into temporary storage.

```sh
python3 tools/apps.py inspect sdk/programs/words.json --build sdk/programs/words.c
python3 tools/apps.py create sdk/programs/words.json --build sdk/programs/words.c \
    --key "$d/owner.key" --out "$d/words.disk"
python3 tools/apps.py install "$d/words.disk" sdk/programs/orbit.json \
    --build sdk/programs/orbit.cpp --key "$d/owner.key" --out "$d/both.disk"
python3 tools/apps.py list "$d/both.disk" --public "$d/owner.pub" --verbose
python3 tools/run.py --media media/workshop-core-owner --lite --live --programs "$d/both.disk"
```

`list` verifies the catalog signature and every executable hash. The kernel checks the signed catalog against the boot key and verifies each program at launch. Signing records your approval. It does not establish that the code is safe. Use disposable guests without private data.

## Run and inspect apps in the guest

Press **F4** and try the following commands.

| Command | Expected result |
|---|---|
| `apps` | List built-in and installed programs |
| `apps english` | Find Words by its description. Search covers signed app names, titles and summaries, ignoring case. |
| `appinfo words` | Show version, ABI, console access and launch command |
| `exec words this is a fine day` | Display `Words = 5   Letters = 14   Longest = 4` |
| `appinfo orbit` | Show the window and focused input permission |
| `exec orbit` | Open the fractal explorer. Click to zoom, press C to change colors and Q to quit. |

**F1** also finds installed apps by title or name. Select Orbit and press **Enter**. Only one job can run at a time. Press **Esc** to stop it. To check the boot log for successful enrollment, add `--check` to the launcher command. An invalid signature, a mismatched key or a missing public key prevents enrollment of that catalog.

## Update or remove an app

After editing Words and its manifest version, sign a new disk. To remove Orbit, use its exact app name. Select either output with `--programs` on the next boot.

```sh
python3 tools/apps.py update "$d/both.disk" sdk/programs/words.json \
    --build sdk/programs/words.c --key "$d/owner.key" --out "$d/updated.disk"
python3 tools/apps.py uninstall "$d/updated.disk" orbit \
    --key "$d/owner.key" --out "$d/without-orbit.disk"
```

Existing disks are preserved. Updates that change the ABI, including requests for a new window grant, require `--allow-abi-change`. Review those changes before approving. Version strings are descriptive and the kernel accepts older disks signed by the same key.

## Package your own program

Use the [native interface](../sdk/aster.h) and a JSON manifest like the examples. The application name is a case-sensitive identifier of at most 23 characters. Keep the catalog within 128 apps, 8 MiB per executable and 128 MiB per disk.

* For a single trusted C, C++ or Rust SDK source, pass `--build`. The manifest's `file` must match the source filename with its extension changed to `.elf`. Use `native-v2` for console apps or `window-v2` for a 480 × 272 window with focused input.
* To inspect and sign the same precompiled bytes, use `python3 tools/sdk.py SOURCE OUTPUT.elf` and place the ELF beside its manifest. Omit `--build` and pass one or more manifest paths to `create` or `install`. The SDK compiler does not create `hosted-v1` binaries.
* For a guest regression check, use `python3 tests/signed_apps_guest.py --media media/workshop-core-owner --programs "$d/both.disk" --output "$d/proof"`. Add `--ovmf /usr/share/OVMF` for UEFI and `--stock media/workshop-core` to check rejection in a standard Core build.
