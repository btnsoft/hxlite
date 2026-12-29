class Main {
	static inline function after(step:Void->Void, value:Int) {
		step();
		return value;
	}

	static function main() {
		var x = 1;
		trace(after(() -> x = 50, x));
	}
}
