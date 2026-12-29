class Main { static function main() { switch ((Main:Class<Dynamic>)) { case String | String: trace(1); case Main | Main: trace(3); case _: trace(2); } } }
