package haxe.ds;

/** Hash table owned by the virtual machine. The mode selects how keys compare. */
extern class NativeMap {
	static function create(mode:Int):Dynamic;
	static function get(m:Dynamic, k:Dynamic):Dynamic;
	static function set(m:Dynamic, k:Dynamic, v:Dynamic):Void;
	static function exists(m:Dynamic, k:Dynamic):Bool;
	static function remove(m:Dynamic, k:Dynamic):Bool;
	/* The keys or values have already been copied out of the table. */
	static function snapshot<T>(data:Array<T>):Iterator<T> {
		var at = 0;
		return {hasNext: () -> at < data.length, next: () -> at < data.length ? data[at++] : null};
	}
	static function keys(m:Dynamic):Array<Dynamic>;
	static function clear(m:Dynamic):Void;
	static function copy(m:Dynamic):Dynamic;
	static function toString(m:Dynamic):String;
}
