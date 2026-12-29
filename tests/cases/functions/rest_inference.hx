class Main {
	static function pack<T>(...r:T):Array<T> return r.toArray();
	static function head<T>(h:T, ...r:T):Array<T> return [h].concat(r.toArray());
	static function call(f:{b:String->Int}) return f.b;
	static function main() {
		var a = pack(5, 6.5, 7);
		var f:Array<Float> = a;
		trace(f);
		trace(pack("x", "y").join("-"));
		trace(pack().length);
		trace(head(1.5, 2, 3));
		trace(pack(...[1, 2]).length);
		function pick(o) return o.b;
		trace(pick({b: (s) -> s.length})("1234"));
		trace(pick({b: (s) -> s.length})({length: 10}));
	}
}
