abstract A(Dynamic) { @:to function t1():Null<Int> return cast this; }
class Main {
	static function bound<T:Int>(a:T):T return a;
	static function main() { var q = bound((null : A)); q.none; }
}
