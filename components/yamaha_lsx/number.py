import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number

from . import CONF_YAMAHA_LSX_ID, YamahaLSXHub, yamaha_lsx_ns

DEPENDENCIES = ["yamaha_lsx"]

YamahaLSXVolumeNumber = yamaha_lsx_ns.class_("YamahaLSXVolumeNumber", number.Number)

CONFIG_SCHEMA = number.number_schema(
    YamahaLSXVolumeNumber,
    icon="mdi:volume-high",
).extend(
    {
        cv.GenerateID(CONF_YAMAHA_LSX_ID): cv.use_id(YamahaLSXHub),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_YAMAHA_LSX_ID])
    var = await number.new_number(config, min_value=0, max_value=60, step=1)
    cg.add(var.set_parent(parent))
    cg.add(parent.set_volume_number(var))
