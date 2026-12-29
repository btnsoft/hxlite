typedef P = {x:Int, ?t:String};
class Main {
	static function f() return {x: 1};
	static function main() {
		var o = {x: 1}, p:P = o;
		trace(p);
		p = f();
	}
}
