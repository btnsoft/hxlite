class Main {
	@:generic static function same<T>(a:T):T return a;
	static function main() {
		var list = [];
		same(list);
		list.push(1);
	}
}
