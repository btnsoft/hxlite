class Main {
	static function ap(g:(Int->Int)->Array<Int>) return g(x -> x + 1);
	static function main() {
		var a = [1, 2], f = a.map;
		a.push(3);
		Sys.println(f(x -> x * 2));
		Sys.println(ap([1, 2].map));
		Sys.println([1].map.bind(x -> x + 1)());
		Sys.println(Reflect.isFunction([1].map));
	}
}
