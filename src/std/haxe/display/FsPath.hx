package haxe.display;

abstract FsPath(String) {
	public inline function new(path:String) this = path;

	public inline function toString():String return this;
}
