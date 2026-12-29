import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import light
from esphome.const import CONF_DEFAULT_TRANSITION_LENGTH, CONF_OUTPUT_ID

from . import CONF_YAMAHA_LSX_ID, YamahaLSXHub, yamaha_lsx_ns

DEPENDENCIES = ["yamaha_lsx"]

YamahaLSXLight = yamaha_lsx_ns.class_("YamahaLSXLight", light.LightOutput)

CONFIG_SCHEMA = light.BRIGHTNESS_ONLY_LIGHT_SCHEMA.extend(
    {
        cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(YamahaLSXLight),
        cv.GenerateID(CONF_YAMAHA_LSX_ID): cv.use_id(YamahaLSXHub),
        cv.Optional(
            CONF_DEFAULT_TRANSITION_LENGTH, default="0s"
        ): cv.positive_time_period_milliseconds,
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_YAMAHA_LSX_ID])
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    cg.add(var.set_parent(parent))
    cg.add(parent.set_light_output(var))
    await light.register_light(var, config)
