class C { public function new() {} }
class Main {
	static function f<T:C>(a:T) return 5;
	static function main() f(1);
}
