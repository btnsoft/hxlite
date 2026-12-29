class Main {
	static function f<T:{a:Int} & {b:String}>(x:T) {}
	static function main() {
		f({a: 1, b: "", c: 2});
		f({a: 1});
	}
}
