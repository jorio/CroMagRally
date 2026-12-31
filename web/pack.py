#!/usr/bin/env python3
"""Packs the game's Data folder for the web.

- data/core.pack: everything needed for the menus, and shared by all tracks
- data/track<N>.pack: one track (N as in the game's --track option), downloaded when it's played
- music/<Name>.mp3

A pack is a gzipped file: the length of a JSON index (4 bytes, little endian), the
index ([[name, size], ...]), then the contents of all files, one after another.
"""

import argparse
import concurrent.futures
import gzip
import json
import os
import pathlib
import struct
import subprocess

# Same order as in ReadDataFromPlayfieldFile & LoadLevelArt (Source/System/File.c)
TRACKS = [
	('StoneAge_Desert', 'desert'),
	('StoneAge_Jungle', 'jungle'),
	('StoneAge_Ice', 'ice'),
	('BronzeAge_Crete', 'crete'),
	('BronzeAge_China', 'china'),
	('BronzeAge_Egypt', 'egypt'),
	('IronAge_Europe', 'europe'),
	('IronAge_Scandinavia', 'scandinavia'),
	('IronAge_Atlantis', 'atlantis'),
	('Battle_StoneHenge', 'stonehenge'),
	('Battle_Aztec', 'aztec'),
	('Battle_Coliseum', 'coliseum'),
	('Battle_Maze', 'crete'),
	('Battle_Celtic', 'crete'),
	('Battle_TarPits', 'tarpits'),
	('Battle_Spiral', 'crete'),
	('Battle_Ramps', 'ramps'),
]


def write_pack(out, data, names):
	blobs = [(data / name).read_bytes() for name in names]
	index = json.dumps([[n, len(b)] for n, b in zip(names, blobs)]).encode()
	raw = struct.pack('<I', len(index)) + index + b''.join(blobs)
	packed = gzip.compress(raw, 9, mtime=0)
	out.write_bytes(packed)
	return f'{out.name}: {len(names)} files, {len(raw) / 1e6:.1f} MB, compressed {len(packed) / 1e6:.1f} MB'


def compress_song(ffmpeg, src, out):
	if out.exists() and out.stat().st_mtime > src.stat().st_mtime:
		return f'{out.name}: up to date'
	tmp = out.with_suffix('.tmp')
	subprocess.run([ffmpeg, '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-threads', '1',
		'-i', str(src), '-c:a', 'libmp3lame', '-q:a', '4', '-f', 'mp3', str(tmp)], check=True)
	tmp.replace(out)
	return f'{out.name}: {out.stat().st_size / 1e6:.1f} MB'


def main():
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument('data', type=pathlib.Path)
	parser.add_argument('site', type=pathlib.Path)
	parser.add_argument('--ffmpeg', default='ffmpeg', help='leave empty to skip the music')
	args = parser.parse_args()

	songs = sorted((args.data / 'Audio').glob('*.aiff'))
	files = {p.relative_to(args.data).as_posix() for p in args.data.rglob('*')
		if p.is_file() and p not in songs and not p.name.startswith('.')}

	packs = {}
	for i, (terrain, model) in enumerate(TRACKS, 1):
		packs[f'track{i}.pack'] = [f'Terrain/{terrain}.ter', f'Terrain/{terrain}.ter.rsrc', f'Models/{model}.bg3d']

	in_tracks = {name for names in packs.values() for name in names}
	missing = in_tracks - files
	if missing:
		raise SystemExit(f'missing: {sorted(missing)}')
	packs['core.pack'] = sorted(files - in_tracks)

	(args.site / 'data').mkdir(parents=True, exist_ok=True)
	(args.site / 'music').mkdir(parents=True, exist_ok=True)

	with concurrent.futures.ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:
		jobs = [pool.submit(write_pack, args.site / 'data' / out, args.data, names) for out, names in packs.items()]
		if args.ffmpeg:
			jobs += [pool.submit(compress_song, args.ffmpeg, s, args.site / 'music' / (s.stem + '.mp3')) for s in songs]
		for job in jobs:
			print(job.result())


if __name__ == '__main__':
	main()
