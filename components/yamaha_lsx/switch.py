import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import ICON_POWER

from . import CONF_YAMAHA_LSX_ID, YamahaLSXHub, yamaha_lsx_ns

DEPENDENCIES = ["yamaha_lsx"]

YamahaLSXPowerSwitch = yamaha_lsx_ns.class_("YamahaLSXPowerSwitch", switch.Switch)

CONFIG_SCHEMA = switch.switch_schema(
    YamahaLSXPowerSwitch,
    icon=ICON_POWER,
).extend(
    {
        cv.GenerateID(CONF_YAMAHA_LSX_ID): cv.use_id(YamahaLSXHub),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_YAMAHA_LSX_ID])
    var = await switch.new_switch(config)
    cg.add(var.set_parent(parent))
    cg.add(parent.set_power_switch(var))
