import haxe.http.HttpMethod;

// Macros find the values of an enum abstract by its metadata, also in the standard library.
class Main {
	static function main() {
		trace(Values.of(HttpMethod).length, Values.of(HttpMethod)[1]);
	}
}
