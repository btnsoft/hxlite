class Main {
	static inline function next() {
		static var count = 5;
		return count++;
	}
	static function main() {
		trace(next());
	}
}
