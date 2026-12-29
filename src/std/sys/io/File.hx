package sys.io;

class File {
	public static function getBytes(path:String):haxe.io.Bytes {
		if (path == null) throw "Null Access";
		if (!OpenFiles.exists(path) || OpenFiles.isDirectory(path)) throw "Could not read file " + path;
		var f = read(path), b = f.readAll();
		f.close();
		return b;
	}
	public static function getContent(path:String):String {
		var b = getBytes(path);
		return b.getString(0, b.length);
	}
	public static function saveBytes(path:String, bytes:haxe.io.Bytes):Void {
		var f = write(path);
		f.write(bytes);
		f.close();
	}
	public static function saveContent(path:String, content:String):Void saveBytes(path, haxe.io.Bytes.ofString(content));

	public static function read(path:String, binary:Bool = true):FileInput return new FileInput(OpenFiles.open(path, binary ? "rb" : "r"));
	public static function write(path:String, binary:Bool = true):FileOutput return new FileOutput(OpenFiles.open(path, binary ? "wb" : "w"));
	public static function append(path:String, binary:Bool = true):FileOutput return new FileOutput(OpenFiles.open(path, binary ? "ab" : "a"));
	public static function update(path:String, binary:Bool = true):FileOutput return new FileOutput(OpenFiles.open(path, binary ? "r+b" : "r+"));

	public static function copy(srcPath:String, dstPath:String):Void {
		var from = read(srcPath), to = write(dstPath);
		to.writeInput(from);
		from.close();
		to.close();
	}
}
