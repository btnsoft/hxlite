interface G<V> { function get(k:Int):V; var last:V; }
class M<V> implements G<V> {
	var m = new Map<Int, V>();
	public var last:Null<V>;
	public function new() {}
	public function get(k:Int) return last = m[k];
	public function put(k:Int, v:Null<V>) m[k] = v;
}
class S<V> extends M<V> { override public function put(k:Int, v:V) super.put(k + 1, v); }
class Main { static function main() { var s = new S<String>(); s.put(1, "a"); trace(s.get(1), s.get(2), s.last); } }
