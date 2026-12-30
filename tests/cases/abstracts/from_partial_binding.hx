abstract Tag(String) from String to String {}

enum Result<T, E> {
	Fail(error:E);
	Ok(value:T);
}

abstract Reply<T>(Result<T, String>) from Result<T, String> {
	@:from static function wrap<T>(value:T):Reply<T>
		return Ok(value);
}

class Main {
	static function show<T>(reply:Reply<T>)
		Sys.println(reply);

	static function main() {
		show(Fail(("error":Tag)));
		show(1);
	}
}
