class Main {
	static function main() {
		inline function mul(x:Int) return x * 2;
		trace(mul(3));
		trace([1].map(mul));
	}
}
