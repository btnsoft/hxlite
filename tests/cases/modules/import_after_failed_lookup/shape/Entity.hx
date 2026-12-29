package shape;

import tool.Auto;
import tool.Base;
import tool.Named;

class Entity extends Base implements Named {
    public function new() super();
    public function name() return "entity of " + kind;
}
