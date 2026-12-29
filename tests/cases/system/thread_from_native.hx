import sys.thread.Thread;

class Table<K, V> {
	final map:haxe.ds.ObjectMap<{}, V> = new haxe.ds.ObjectMap();

	function new() {}

	public static function make<K:{}, V>():Table<K, V>
		return new Table();

	public function set(key:Thread, value:V)
		map.set(cast key, value);

	public function get(key:Thread):V
		return map.get(cast key);
}

// A thread comes from an object, so it may stand where an object is asked for.
class Main {
	static function main() {
		var names:Table<Thread, String> = Table.make();
		var me = Thread.current();
		names.set(me, "main");
		trace(names.get(me));
	}
}
