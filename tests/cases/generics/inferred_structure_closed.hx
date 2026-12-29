class Main {
	static function name(x) {
		return x.name;
	}

	static function main() {
		trace(name({name: "a"}));
		trace(name({
			name: "b",
			age: 2
		}));
	}
}
