package sys;

import sys.io.OpenFiles as Files;

class FileSystem {
	public static function exists(path:String):Bool return Files.exists(path);
	public static function isDirectory(path:String):Bool return Files.isDirectory(path);
	public static function rename(path:String, newPath:String):Void Files.rename(path, newPath);
	public static function deleteFile(path:String):Void Files.remove(path, false);
	public static function deleteDirectory(path:String):Void Files.remove(path, true);
	public static function absolutePath(relPath:String):String {
		if (haxe.io.Path.isAbsolute(relPath)) return relPath;
		return haxe.io.Path.join([Sys.getCwd(), relPath]);
	}
	public static function fullPath(relPath:String):String return Files.fullPath(relPath);
	public static function stat(path:String):FileStat {
		var i = Files.info(path);
		inline function date(n:Int):Date @:privateAccess {
			var d:Date = Type.createEmptyInstance(Date);
			d.t = i[n];
			return d;
		}
		return {gid: i[0], uid: i[1], atime: date(8), mtime: date(9), ctime: date(10), size: i[6], dev: i[2], ino: i[3], nlink: i[4], rdev: i[5], mode: i[7]};
	}
	public static function createDirectory(path:String):Void Files.makeDirectory(path);
	public static function readDirectory(path:String):Array<String> return Files.list(path);
}
