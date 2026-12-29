typedef Point = {x:Int}
typedef Same = Point;
typedef Pair<T> = {a:T, b:T}

class Future<T> {
	public function new() {}
}

abstract Promise<T>(Future<T>) from Future<T> {
	@:from static function of<T>(v:T):Promise<T>
		return new Future();

	public static function lift<T>(p:Promise<T>):Promise<T>
		return p;

	public static function get<T>(p:Promise<T>):T
		return null;
}

class Main {
	static function main() {
		var p:Point = null, s:Same = null, n:Null<Point> = null, q:Pair<Int> = null;
		Sys.println(M.type(Promise.lift(p)));
		Sys.println(M.type(Promise.get(p)));
		Sys.println(M.type(Promise.get(s)));
		Sys.println(M.type(Promise.get(n)));
		Sys.println(M.type(Promise.get(q)));
		Sys.println(M.type(Promise.get({x: 1})));
	}
}
