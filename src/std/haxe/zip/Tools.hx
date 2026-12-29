package haxe.zip;

class Tools {
	public static function compress(f:Entry, level:Int) {
		if (f.compressed) return;
		var z = Compress.run(f.data, level);
		/* an archive holds the bare stream */
		f.data = z.sub(2, z.length - 6);
		f.dataSize = f.data.length;
		f.compressed = true;
	}
	public static function uncompress(f:Entry) Reader.unzip(f);
}
