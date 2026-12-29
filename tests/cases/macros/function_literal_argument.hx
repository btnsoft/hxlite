class Main {
	static function main() {
		Sys.println(M.apply(function(x) return x * 2));
		Sys.println(M.apply(x -> x + 1, y -> -y));
		Sys.println(M.make(() -> [1, 2].map(x -> x + 1)));
		Sys.println(M.make(() -> {
			var sum = 0;
			for (i in 0...5)
				sum += i;
			sum;
		}));
		Sys.println(M.apply(null));
	}
}
