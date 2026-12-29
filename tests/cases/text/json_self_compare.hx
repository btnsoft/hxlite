class Main {
	static function rt(v:Dynamic):Dynamic return v;
	static function main() {
		var o:Dynamic = {a: 1};
		o.self = o;
		var r = rt(o);
		trace(r.self == r);
	}
}
