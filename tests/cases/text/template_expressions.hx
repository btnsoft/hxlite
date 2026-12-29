class Main { static function main() for (s in [":: x ::", "::1::", "::(x y)::", '::(x + " " + x)::', '::(x + " a")::']) trace(try new haxe.Template(s).execute({x: 1}) catch (e) "EXC " + e.message); }

