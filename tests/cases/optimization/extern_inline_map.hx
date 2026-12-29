class Main {
	extern static inline function getMap<K, T>(k:K, t:T):Map<K, T> { var m = new Map<K, T>(); m.set(k, t); return m; }
	extern static inline function two<K>(k:K) { var m = getMap(k, 1); m.set(k, 2); return m; }
	static function main() {
		var m = getMap("a", 1); trace(m.get("a"), Type.getClassName(Type.getClass((cast m : haxe.Constraints.IMap<String, Int>))));
		var n = getMap(3, "x"); trace(n, Type.getClassName(Type.getClass((cast n : haxe.Constraints.IMap<Int, String>))));
		trace(two("q"), two(9));
	}
}
