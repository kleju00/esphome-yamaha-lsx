import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_YAMAHA_LSX_ID, YamahaLSXHub

DEPENDENCIES = ["yamaha_lsx"]

CONF_STATUS_2002_B1 = "status_2002_byte1"
CONF_STATUS_2002_B2 = "status_2002_byte2"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_YAMAHA_LSX_ID): cv.use_id(YamahaLSXHub),
        cv.Optional(CONF_STATUS_2002_B1): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_STATUS_2002_B2): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_YAMAHA_LSX_ID])
    if CONF_STATUS_2002_B1 in config:
        sens = await sensor.new_sensor(config[CONF_STATUS_2002_B1])
        cg.add(parent.set_status_2002_b1_sensor(sens))
    if CONF_STATUS_2002_B2 in config:
        sens = await sensor.new_sensor(config[CONF_STATUS_2002_B2])
        cg.add(parent.set_status_2002_b2_sensor(sens))
