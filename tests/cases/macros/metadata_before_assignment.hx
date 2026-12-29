class Counter {
	var ticks = 5;
	var bits = -16;

	public function new() {}

	function ready():Bool return ticks > 3;
}

class Main {
	static function main() {
		for (line in M.groups())
			Sys.println(line);

		var c = new Counter(), last = 1, renew = 64;
		if (@:privateAccess c.ticks >= last + (renew >> 5) || @:privateAccess c.ticks < last)
			Sys.println("due");
		if (c == null || @:privateAccess !c.ready() || last == 1)
			Sys.println("first");
		@:privateAccess c.bits >>>= 28;
		Sys.println(@:privateAccess c.bits);
	}
}
