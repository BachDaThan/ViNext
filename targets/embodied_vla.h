#ifndef VINEXT_EMBODIED_VLA_H
#define VINEXT_EMBODIED_VLA_H

#include "../graphics_physics/gp.h"
#include "proofgrid_proto.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v8.0 Genesis-Reality — Programmable Matter & Embodied Physical World Interface
 *   - 128-catom Claytronics swarm assembler (3D SDF + PINO thermal + 10 kHz PID + ProofGrid)
 *   - 6-DOF IMU quaternion filter + 24^3 TSDF LiDAR/RGB-D voxel fusion + VLA reflex guard
 */

#define EVLA_MAX_CATOMS 128
#define EVLA_TSDF_N     24
#define EVLA_TSDF_VOX   (EVLA_TSDF_N * EVLA_TSDF_N * EVLA_TSDF_N)

typedef enum {
    EVLA_SHAPE_SPHERE = 0,
    EVLA_SHAPE_TORUS  = 1,
    EVLA_SHAPE_BOX    = 2,
    EVLA_SHAPE_SCENE  = 3  /* reuses graphics_physics/sdf.c sdf_scene() */
} evla_shape_t;

typedef struct {
    vec3_t pos, vel, target;
    vec3_t err_int, err_prev;
} evla_catom_t;

typedef struct {
    evla_shape_t shape;
    int          catom_count;
    int          steps;
    double       init_mean_err_m;
    double       final_mean_err_m;
    double       final_max_sdf_m;
    double       min_pair_dist_m;
    int          collisions_prevented;
    double       pino_pde_err;
    double       pino_l2_err;
    double       thermal_throttle; /* 1.0 = nominal, < 1.0 = throttled */
    int          shard_verified;   /* PG_MATTER_PLAN=8 SLH-DSA roundtrip */
} evla_matter_report_t;

float evla_eval_shape_sdf(evla_shape_t shape, vec3_t p);
int   evla_matter_assemble(evla_shape_t shape, int catom_count, int steps, uint64_t seed,
                           pg_shard_t *shard_out, evla_matter_report_t *rep);

/* Called only at completed simulation steps. Return 1 to continue, 0 to
 * checkpoint and suspend, or a negative value to stop without a checkpoint.
 * On return 1, checkpoint_size is the number of verified packet bytes written.
 * A resumed report counts collisions in its current segment only. Do not
 * treat a checkpoint received from an untrusted sender as authenticated. */
typedef int (*evla_power_gate_fn)(void *context, uint32_t completed);
int evla_matter_assemble_gated(evla_shape_t shape, int catom_count, int steps, uint64_t seed,
                              pg_shard_t *shard_out, evla_matter_report_t *rep,
                              evla_power_gate_fn gate, void *context,
                              const uint8_t *resume, size_t resume_size,
                              uint8_t *checkpoint, size_t checkpoint_cap, size_t *checkpoint_size);

/* ---- 6-DOF IMU Complementary Quaternion Filter + 24^3 TSDF World Model ---- */
typedef struct {
    float qw, qx, qy, qz;
    vec3_t pos;
    vec3_t vel;
} evla_pose_t;

typedef struct {
    float  voxel_size;
    float  trunc_dist;
    vec3_t origin; /* world min corner */
    float  tsdf[EVLA_TSDF_VOX];
    float  weight[EVLA_TSDF_VOX];
    uint64_t rays_integrated;
} evla_tsdf_t;

typedef struct {
    vec3_t safe_vel;
    float  clearance_m;
    int    estop_triggered;
    int    avoidance_active;
    char   reason[48];
} evla_reflex_t;

typedef struct {
    double   quat_norm;
    double   tilt_err_deg;
    uint64_t rays_integrated;
    int      observed_voxels;
    double   surface_rmse_m;     /* TSDF zero-crossing vs ground-truth sphere */
    int      reflex_blocked_obs; /* 1 if VLA reflex caught obstacle directly ahead */
    int      reflex_clear_ok;    /* 1 if VLA reflex allowed clear-path velocity */
} evla_fusion_report_t;

void  evla_pose_init(evla_pose_t *p);
void  evla_imu_update(evla_pose_t *p, vec3_t gyro_rad_s, vec3_t accel_m_s2, float dt);
void  evla_tsdf_init(evla_tsdf_t *g, vec3_t origin, float voxel_size, float trunc_dist);
void  evla_tsdf_integrate_ray(evla_tsdf_t *g, vec3_t sensor_pos, vec3_t ray_dir_unit, float depth_m);
float evla_tsdf_query(const evla_tsdf_t *g, vec3_t p);
void  evla_vla_reflex(const evla_tsdf_t *g, const evla_pose_t *pose, vec3_t cmd_vel,
                      float min_clearance_m, evla_reflex_t *out);
int   evla_sensor_fusion_selftest(evla_fusion_report_t *rep);

#endif
