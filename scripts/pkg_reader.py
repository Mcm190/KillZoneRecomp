#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Reads single files out of the player's own PS4 package (a decryptable one made from a dump).

Some extraction tools write another file's bytes into part of the game's language folders (sizes and
names stay right). scripts/language_files.py finds those files; this module reads what the PKG itself holds
from the .pkg they came from. Read only, standard library plus the system's libcrypto.
"""
import collections
import ctypes
import ctypes.util
import hashlib
import hmac
import mmap
import struct
import zlib

BLOCK = 0x10000
SECTOR = 0x1000
PFS_MAGIC = 20130315
ZERO_PASSCODE = b'0' * 32


class PkgError(ValueError):
    pass


class Xts:
    """AES-128-XTS decryption of 4 KiB sectors."""

    def __init__(self, data_key, tweak_key):
        for name in (ctypes.util.find_library('crypto'), 'libcrypto.so.3', 'libcrypto.so.1.1', 'libcrypto-3-x64.dll'):
            try:
                self.lib = ctypes.CDLL(name) if name else None
            except OSError:
                self.lib = None
            if self.lib:
                break
        if not self.lib:
            raise PkgError('libcrypto (OpenSSL) not found')
        for name in ('EVP_CIPHER_CTX_new', 'EVP_aes_128_xts'):
            getattr(self.lib, name).restype = ctypes.c_void_p
        self.ctx = ctypes.c_void_p(self.lib.EVP_CIPHER_CTX_new())
        self.key = data_key + tweak_key
        if self.lib.EVP_DecryptInit_ex(self.ctx, ctypes.c_void_p(self.lib.EVP_aes_128_xts()), None, self.key, None) != 1:
            raise PkgError('AES-XTS is not available')
        self.lib.EVP_CIPHER_CTX_set_padding(self.ctx, 0)

    def decrypt(self, sector, data):
        out = ctypes.create_string_buffer(SECTOR)
        length = ctypes.c_int()
        result = []
        for i in range(0, len(data), SECTOR):
            self.lib.EVP_DecryptInit_ex(self.ctx, None, None, None, struct.pack('<QQ', sector + i // SECTOR, 0))
            if self.lib.EVP_DecryptUpdate(self.ctx, out, ctypes.byref(length), bytes(data[i:i + SECTOR]), SECTOR) != 1:
                raise PkgError('decryption failed')
            result.append(out.raw)
        return b''.join(result)


class Pkg:
    def __init__(self, path, passcode=ZERO_PASSCODE):
        self.file = open(path, 'rb')
        self.map = mmap.mmap(self.file.fileno(), 0, access=mmap.ACCESS_READ)
        head = self.map[:0x1000]
        if head[:4] != b'\x7fCNT':
            raise PkgError('not a PS4 package')
        self.content_id = head[0x40:0x64]
        self.pfs, self.pfs_size = struct.unpack_from('>QQ', head, 0x410)
        header = self.map[self.pfs:self.pfs + 0x400]
        if struct.unpack_from('<q', header, 8)[0] != PFS_MAGIC:
            raise PkgError('no file system image in the package')
        digest = hashlib.sha256
        ekpfs = digest(digest(struct.pack('>I', 1)).digest() +
                       digest(self.content_id.ljust(48, b'\0')).digest() + passcode).digest()
        keys = hmac.new(ekpfs, struct.pack('<I', 1) + header[0x370:0x380], digest).digest()
        self.xts = Xts(keys[16:], keys[:16])
        self.base = self._find_image()
        self._blocks()
        self.cache = collections.OrderedDict()
        self._inodes()

    def close(self):
        self.map.close()
        self.file.close()

    def outer(self, offset, size):
        """Decrypted bytes of the outer image."""
        start = offset // SECTOR * SECTOR
        end = -(-(offset + size) // SECTOR) * SECTOR
        data = self.xts.decrypt(start // SECTOR, self.map[self.pfs + start:self.pfs + end])
        return data[offset - start:offset - start + size]

    def _find_image(self):
        """The inner image (pfs_image.dat) starts at a block boundary with PFSC, and is one contiguous run."""
        for block in range(1, min(4096, self.pfs_size // BLOCK)):
            if self.outer(block * BLOCK, SECTOR)[:4] == b'PFSC':
                return block * BLOCK
        raise PkgError('the package cannot be decrypted (it is not one made from a dump)')

    def _blocks(self):
        head = self.outer(self.base, 0x30)
        self.block_size = struct.unpack_from('<Q', head, 0x10)[0]
        table, _, length = struct.unpack_from('<QQQ', head, 0x18)
        count = length // self.block_size
        self.offsets = struct.unpack(f'<{count + 1}Q', self.outer(self.base + table, 8 * (count + 1)))

    def block(self, index):
        if index in self.cache:
            self.cache.move_to_end(index)
            return self.cache[index]
        start, end = self.offsets[index], self.offsets[index + 1]
        data = self.outer(self.base + start, min(end - start, self.block_size))
        if end - start < self.block_size:
            data = zlib.decompress(data)
        elif end - start > self.block_size:
            data = bytes(self.block_size)
        if len(data) != self.block_size:
            raise PkgError(f'block {index} is damaged')
        self.cache[index] = data
        if len(self.cache) > 64:
            self.cache.popitem(last=False)
        return data

    def _inodes(self):
        header = self.block(0)
        if struct.unpack_from('<q', header, 8)[0] != PFS_MAGIC:
            raise PkgError('the inner image has no file system')
        self.pfs_block = struct.unpack_from('<I', header, 0x20)[0]
        count = struct.unpack_from('<q', header, 0x30)[0]
        blocks = struct.unpack_from('<q', header, 0x40)[0]
        per_block = self.pfs_block // 0xA8
        self.inodes = []
        for b in range(blocks):
            data = self.read_raw((b + 1) * self.pfs_block, self.pfs_block)
            for i in range(min(per_block, count - len(self.inodes))):
                mode, _, flags, size, stored = struct.unpack_from('<HHIqq', data, i * 0xA8)
                nblocks, *direct = struct.unpack_from('<I12i5i', data, i * 0xA8 + 0x60)
                self.inodes.append((mode, flags, size, stored, nblocks, direct))
        self.root = struct.unpack_from('<q', header, 0x48)[0]

    def read_raw(self, offset, size):
        parts = []
        while size > 0:
            index, skip = divmod(offset, self.block_size)
            part = self.block(index)[skip:skip + size]
            parts.append(part)
            offset += len(part)
            size -= len(part)
        return b''.join(parts)

    def extents(self, inode):
        """Device blocks of an inode: db[1] == -1 means one contiguous run."""
        _, _, size, _, nblocks, db = self.inodes[inode]
        count = max(nblocks, -(-size // self.pfs_block))
        if count <= 1 or db[1] == -1:
            return [(db[0], count)]
        numbers = [n for n in db[:12]][:count]
        per = self.pfs_block // 4

        def indirect(block, level):
            table = struct.unpack(f'<{per}i', self.read_raw(block * self.pfs_block, self.pfs_block))
            for entry in table:
                if len(numbers) >= count:
                    return
                if level:
                    indirect(entry, level - 1)
                else:
                    numbers.append(entry)
        for level in range(5):
            if len(numbers) < count:
                indirect(db[12 + level], level)
        return [(n, 1) for n in numbers]

    def chunks(self, inode):
        size = self.inodes[inode][2]
        for start, count in self.extents(inode):
            for i in range(count):
                if size <= 0:
                    return
                take = min(size, self.pfs_block)
                yield self.read_raw((start + i) * self.pfs_block, take)
                size -= take

    def entries(self, inode):
        for data in self.chunks(inode):
            at = 0
            while at + 16 <= len(data):
                ino, kind, name_size, size = struct.unpack_from('<iiii', data, at)
                if size <= 0:
                    break
                if kind:
                    yield data[at + 16:at + 16 + name_size].decode('utf-8', 'replace'), kind, ino
                at += size

    def files(self):
        """{path: inode} of the game's files."""
        root = next(ino for name, _, ino in self.entries(self.root) if name == 'uroot')
        found, stack = {}, [('', root)]
        while stack:
            prefix, inode = stack.pop()
            for name, kind, ino in self.entries(inode):
                if kind == 2:
                    found[prefix + name] = ino
                elif kind == 3:
                    stack.append((prefix + name + '/', ino))
        return found

    def size(self, inode):
        return self.inodes[inode][2]
