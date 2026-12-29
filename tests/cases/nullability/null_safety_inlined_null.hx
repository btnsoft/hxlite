@:nullSafety class Main {
	static inline function find(n:Int):Null<String>
		return n > 0 ? "a" : null;

	static function size(n:Int):Int
		return find(n).length;

	static function main() {
		trace(size(1));
	}
}
