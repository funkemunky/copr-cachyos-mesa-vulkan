import hashlib
import importlib.util
import io
from pathlib import Path
import tarfile
import unittest

_spec = importlib.util.spec_from_file_location(
    "update", Path(__file__).resolve().parents[1] / "scripts/update.py"
)
update = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(update)

BASE_SPEC = """# Header
%global cachyos_epoch 3
%global cachyos_version 26.3.2
%global cachyos_release 1
%global lib32_release 1
%global spec_release 2
Name: mesa-vulkan-drivers-cachyos
"""


def make_sha(seed):
    return hashlib.sha256(seed.encode("utf-8")).hexdigest()


def build_db_tar(
    ver64="3:26.3.2-1",
    ver32="3:26.3.2-1",
    overrides=None,
    omit=(),
    sha_salt="",
):
    overrides = overrides or {}
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w") as tf:
        for pkgs, base, ver in (
            (update.PKGS64, "mesa", ver64),
            (update.PKGS32, "lib32-mesa", ver32),
        ):
            for name in pkgs:
                if name in omit:
                    continue
                fields = {
                    "NAME": name,
                    "BASE": base,
                    "VERSION": ver,
                    "FILENAME": f"{name}-{ver}-{update.SUFFIX}",
                    "SHA256SUM": make_sha(f"{name}:{ver}:{sha_salt}"),
                }
                if name in overrides:
                    fields.update(overrides[name])
                blocks = [f"%{k}%\n{v}\n" for k, v in fields.items()]
                blocks.append("%DEPENDS%\nglibc\nlibdrm\n")
                payload = "\n".join(blocks).encode("utf-8")
                info = tarfile.TarInfo(name=f"{name}-{fields['VERSION']}/desc")
                info.size = len(payload)
                tf.addfile(info, io.BytesIO(payload))
    return buf.getvalue()


class UpdateTests(unittest.TestCase):
    def make_parsed(self, **kwargs):
        return update.parse_db(build_db_tar(**kwargs))

    def initial_sums(self, **kwargs):
        _, _, sums = update.collect(self.make_parsed(**kwargs))
        return update.format_sums(sums)

    def test_noop_when_up_to_date(self):
        db = self.make_parsed()
        sums = self.initial_sums()
        new_spec, new_sums, changed, _ = update.plan(BASE_SPEC, sums, db)
        self.assertFalse(changed)
        self.assertEqual(new_spec, BASE_SPEC)
        self.assertEqual(new_sums, sums)

    def test_version_bump_updates_fields_resets_spec_release_and_sums(self):
        old_sums = self.initial_sums()
        db = self.make_parsed(ver64="3:26.4.0-1", ver32="3:26.4.0-1")
        new_spec, new_sums, changed, _ = update.plan(BASE_SPEC, old_sums, db)
        self.assertTrue(changed)
        self.assertIn("%global cachyos_epoch 3\n", new_spec)
        self.assertIn("%global cachyos_version 26.4.0\n", new_spec)
        self.assertIn("%global cachyos_release 1\n", new_spec)
        self.assertIn("%global lib32_release 1\n", new_spec)
        self.assertIn("%global spec_release 1\n", new_spec)
        self.assertNotEqual(new_sums, old_sums)
        self.assertIn("vulkan-intel-3:26.4.0-1-x86_64_v3.pkg.tar.zst\n", new_sums)
        self.assertEqual(len(new_sums.splitlines()), 25)

    def test_lib32_lagging_waits_without_change(self):
        sums = self.initial_sums()
        db = self.make_parsed(ver64="3:26.4.0-1", ver32="3:26.3.2-1")
        new_spec, new_sums, changed, msg = update.plan(BASE_SPEC, sums, db)
        self.assertFalse(changed)
        self.assertEqual(new_spec, BASE_SPEC)
        self.assertEqual(new_sums, sums)
        self.assertIn("lib32 lags", msg)

    def test_64bit_pkgrel_only_bump(self):
        old_sums = self.initial_sums()
        db = self.make_parsed(ver64="3:26.3.2-2", ver32="3:26.3.2-1")
        new_spec, new_sums, changed, _ = update.plan(BASE_SPEC, old_sums, db)
        self.assertTrue(changed)
        self.assertIn("%global cachyos_release 2\n", new_spec)
        self.assertIn("%global lib32_release 1\n", new_spec)
        self.assertIn("%global spec_release 1\n", new_spec)
        self.assertNotEqual(new_sums, old_sums)

    def test_lib32_pkgrel_only_bump(self):
        old_sums = self.initial_sums()
        db = self.make_parsed(ver64="3:26.3.2-1", ver32="3:26.3.2-2")
        new_spec, new_sums, changed, _ = update.plan(BASE_SPEC, old_sums, db)
        self.assertTrue(changed)
        self.assertIn("%global cachyos_release 1\n", new_spec)
        self.assertIn("%global lib32_release 2\n", new_spec)
        self.assertIn("%global spec_release 1\n", new_spec)
        self.assertNotEqual(new_sums, old_sums)

    def test_same_evr_changed_checksum_bumps_spec_release(self):
        old_sums = self.initial_sums(sha_salt="v1")
        db = self.make_parsed(sha_salt="v2")
        new_spec, new_sums, changed, _ = update.plan(BASE_SPEC, old_sums, db)
        self.assertTrue(changed)
        self.assertIn("%global spec_release 3\n", new_spec)
        self.assertNotEqual(new_sums, old_sums)

    def test_older_upstream_leaves_unchanged(self):
        sums = self.initial_sums()
        db = self.make_parsed(ver64="3:26.3.1-5", ver32="3:26.3.1-5")
        new_spec, new_sums, changed, msg = update.plan(BASE_SPEC, sums, db)
        self.assertFalse(changed)
        self.assertEqual(new_spec, BASE_SPEC)
        self.assertEqual(new_sums, sums)
        self.assertIn("older", msg)

    def test_empty_sums_bootstrap_keeps_spec_and_writes_sums(self):
        db = self.make_parsed()
        new_spec, new_sums, changed, _ = update.plan(BASE_SPEC, "", db)
        self.assertTrue(changed)
        self.assertEqual(new_spec, BASE_SPEC)
        self.assertEqual(len(new_sums.splitlines()), 25)

    def test_missing_package_raises(self):
        db = self.make_parsed(omit=("vulkan-intel",))
        with self.assertRaises(ValueError):
            update.collect(db)

    def test_mixed_version_within_group_raises(self):
        db = self.make_parsed(
            overrides={
                "vulkan-radeon": {
                    "VERSION": "3:26.3.3-1",
                    "FILENAME": f"vulkan-radeon-3:26.3.3-1-{update.SUFFIX}",
                }
            }
        )
        with self.assertRaises(ValueError):
            update.collect(db)

    def test_bad_filename_raises(self):
        db = self.make_parsed(
            overrides={"vulkan-intel": {"FILENAME": "vulkan-intel-wrong.pkg.tar.zst"}}
        )
        with self.assertRaises(ValueError):
            update.collect(db)


if __name__ == "__main__":
    unittest.main()
