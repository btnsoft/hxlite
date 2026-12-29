enum Outcome<D> {
	Success(d:D);
	Failure(s:String);
}

/* Two ways lead to a callback, so the unknown part of its argument is not what the first one says. */
abstract Callback<T>(T->Void) from (T->Void) {
	@:from static function ignore<T>(f:() -> Void):Callback<T>
		return null;
}

abstract Result<T>(Int->T) from (Int->T) {
	@:from static function list<T>(f:Array<T>):Result<T>
		return null;
}

class Main {
	static function run<T>(value:T, cb:Callback<T>) {}

	static function make<T>(cb:Result<T>) {}

	static function main() {
		run("s", function(o) M.note(o));
		run(null, function(o) M.note(o));
		run([], function(o) M.note(o));
		run(Success([]), function(o) M.note(o));
		make(o -> {
			var list = [];
			if (o == 9)
				return list;
			M.note(list);
			return list;
		});
		Sys.println(M.notes());
	}
}
